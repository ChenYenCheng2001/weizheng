// CUPTI injection probe, loaded by the CUDA driver via CUDA_INJECTION64_PATH.
// Records kernels and memcpys through the Activity API, aggregates them in-process,
// and writes one text summary per process (plus a bounded timeline).
//
// Linux: links CUPTI and writes the summary at exit.
// Windows: loads CUPTI by path (WZ_CUPTI_DLL, else CUDA_PATH\extras\CUPTI\lib64). Nothing may call CUPTI
// while the loader lock is held: a flush from DllMain at exit hung a process for good. So a thread of the probe
// flushes and writes the summary every 100 ms, and at exit, when Windows has already ended that thread, the
// summary is written once more without calling CUPTI. What ran after the last flush is missing; the summary
// says when that flush was, so wz can say so.

#include <cupti.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <time.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

constexpr size_t kBufSize = 8 << 20;
constexpr size_t kMaxSpans = 4000;
constexpr size_t kMaxIntervals = 5'000'000;

struct KStat {
  unsigned long long count = 0, ns = 0, min = ~0ULL, max = 0;
};
struct CStat {
  unsigned long long count = 0, bytes = 0, ns = 0;
};
struct Span {
  char kind;
  unsigned long long start, end;
  std::string name;
};

std::mutex g_mu;
std::unordered_map<std::string, KStat> g_kernels;
CStat g_copies[11];
std::vector<std::pair<unsigned long long, unsigned long long>> g_intervals;
std::vector<Span> g_spans;
unsigned long long g_dropped = 0, g_cal_cupti = 0;
long long g_cal_mono = 0, g_flushed = 0;
std::string g_errors;

// CUPTI entry points: linked on Linux, looked up by name on Windows.
struct Cupti {
  CUptiResult (*register_callbacks)(CUpti_BuffersCallbackRequestFunc, CUpti_BuffersCallbackCompleteFunc) = nullptr;
  CUptiResult (*enable)(CUpti_ActivityKind) = nullptr;
  CUptiResult (*next_record)(uint8_t*, size_t, CUpti_Activity**) = nullptr;
  CUptiResult (*dropped)(CUcontext, uint32_t, size_t*) = nullptr;
  CUptiResult (*flush_all)(uint32_t) = nullptr;
  CUptiResult (*timestamp)(uint64_t*) = nullptr;
  CUptiResult (*result_string)(CUptiResult, const char**) = nullptr;
} g_cupti;

const char* copy_kind(unsigned k) {
  static const char* n[] = {"unknown", "HtoD", "DtoH", "HtoA", "AtoH", "AtoA", "AtoD", "DtoA", "DtoD", "HtoH", "PtoP"};
  return k < 11 ? n[k] : "unknown";
}

void note(const char* what, CUptiResult r) {
  const char* s = nullptr;
  if (g_cupti.result_string) g_cupti.result_string(r, &s);
  g_errors += std::string(g_errors.empty() ? "" : "; ") + what + ": " + (s ? s : "?");
}

#ifdef _WIN32
long long mono_ns() {  // as wz's own clock on Windows (steady_clock, from the performance counter)
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
unsigned long own_pid() { return GetCurrentProcessId(); }
void* buffer(size_t n) { return _aligned_malloc(n, 8); }
void release(void* p) { _aligned_free(p); }
#else
long long mono_ns() {
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<long long>(ts.tv_sec) * 1'000'000'000 + ts.tv_nsec;
}
unsigned long own_pid() { return static_cast<unsigned long>(getpid()); }
void* buffer(size_t n) { return std::aligned_alloc(8, n); }
void release(void* p) { std::free(p); }
#endif

void CUPTIAPI on_request(uint8_t** buf, size_t* size, size_t* max_records) {
  *buf = static_cast<uint8_t*>(buffer(kBufSize));
  *size = *buf ? kBufSize : 0;
  *max_records = 0;
}

void CUPTIAPI on_complete(CUcontext ctx, uint32_t stream, uint8_t* buf, size_t, size_t valid) {
  std::lock_guard<std::mutex> lock(g_mu);
  CUpti_Activity* rec = nullptr;
  while (g_cupti.next_record(buf, valid, &rec) == CUPTI_SUCCESS) {
    if (rec->kind == CUPTI_ACTIVITY_KIND_KERNEL || rec->kind == CUPTI_ACTIVITY_KIND_CONCURRENT_KERNEL) {
      // Leading fields (start, end, name) are stable across CUpti_ActivityKernelN versions.
      const auto* k = reinterpret_cast<const CUpti_ActivityKernel4*>(rec);
      const unsigned long long d = k->end > k->start ? k->end - k->start : 0;
      KStat& s = g_kernels[k->name ? k->name : "?"];
      ++s.count;
      s.ns += d;
      s.min = std::min(s.min, d);
      s.max = std::max(s.max, d);
      if (g_intervals.size() < kMaxIntervals) g_intervals.push_back({k->start, k->end});
      if (g_spans.size() < kMaxSpans) g_spans.push_back({'k', k->start, k->end, k->name ? k->name : "?"});
    } else if (rec->kind == CUPTI_ACTIVITY_KIND_MEMCPY) {
      const auto* m = reinterpret_cast<const CUpti_ActivityMemcpy*>(rec);
      CStat& s = g_copies[m->copyKind < 11 ? m->copyKind : 0];
      ++s.count;
      s.bytes += m->bytes;
      s.ns += m->end > m->start ? m->end - m->start : 0;
      if (g_intervals.size() < kMaxIntervals) g_intervals.push_back({m->start, m->end});
      if (g_spans.size() < kMaxSpans) g_spans.push_back({'m', m->start, m->end, copy_kind(m->copyKind)});
    }
  }
  size_t dropped = 0;
  if (g_cupti.dropped && g_cupti.dropped(ctx, stream, &dropped) == CUPTI_SUCCESS) g_dropped += dropped;
  release(buf);
}

// The summary, with g_mu held. Written to a new file and then moved over the old one, so a reader never sees half.
void write_summary() {
  const char* dir = std::getenv("WZ_PROBE_DIR");
  if (!dir || !*dir) return;
  auto intervals = g_intervals;
  std::sort(intervals.begin(), intervals.end());
  unsigned long long active = 0, cur_s = 0, cur_e = 0;
  for (auto [s, e] : intervals) {
    if (s > cur_e) {
      active += cur_e - cur_s;
      cur_s = s;
      cur_e = e;
    } else {
      cur_e = std::max(cur_e, e);
    }
  }
  active += cur_e - cur_s;
  const std::string path = std::string(dir) + "/cuda." + std::to_string(own_pid()), temp = path + ".new";
  FILE* f = std::fopen(temp.c_str(), "w");
  if (!f) return;
  std::fprintf(f, "wz-cuda 1\ncalib %llu %lld\n", g_cal_cupti, g_cal_mono);
  for (const auto& [name, s] : g_kernels) std::fprintf(f, "kernel %llu %llu %llu %llu %s\n", s.count, s.ns, s.min, s.max, name.c_str());
  for (unsigned k = 0; k < 11; ++k)
    if (g_copies[k].count)
      std::fprintf(f, "memcpy %s %llu %llu %llu\n", copy_kind(k), g_copies[k].count, g_copies[k].bytes, g_copies[k].ns);
  std::fprintf(f, "active %llu\n", active);
  if (g_intervals.size() >= kMaxIntervals) std::fprintf(f, "error interval cap reached; active time is a lower bound\n");
  std::fprintf(f, "dropped %llu\n", g_dropped);
  if (g_flushed) std::fprintf(f, "flushed %lld\n", g_flushed);
  for (const auto& s : g_spans) std::fprintf(f, "span %c %llu %llu %s\n", s.kind, s.start, s.end, s.name.c_str());
  if (!g_errors.empty()) std::fprintf(f, "error %s\n", g_errors.c_str());
  std::fclose(f);
#ifdef _WIN32
  MoveFileExA(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
#else
  std::rename(temp.c_str(), path.c_str());
#endif
}

void flush_and_write() {
  if (g_cupti.flush_all) g_cupti.flush_all(CUPTI_ACTIVITY_FLAG_FLUSH_FORCED);  // calls on_complete
  const long long now = mono_ns();
  std::lock_guard<std::mutex> lock(g_mu);
  g_flushed = now;
  write_summary();
}

void calibrate() {
  // CUPTI's clock against the monotonic clock of wz, with the tightest bracket.
  long long best = -1;
  for (int i = 0; i < 8 && g_cupti.timestamp; ++i) {
    const long long a = mono_ns();
    uint64_t ts = 0;
    g_cupti.timestamp(&ts);
    const long long b = mono_ns();
    if (best < 0 || b - a < best) {
      best = b - a;
      g_cal_cupti = ts;
      g_cal_mono = a + (b - a) / 2;
    }
  }
}

bool start() {
  CUptiResult r;
  if ((r = g_cupti.register_callbacks(on_request, on_complete)) != CUPTI_SUCCESS) note("register", r);
  if ((r = g_cupti.enable(CUPTI_ACTIVITY_KIND_CONCURRENT_KERNEL)) != CUPTI_SUCCESS) note("enable kernel", r);
  if ((r = g_cupti.enable(CUPTI_ACTIVITY_KIND_MEMCPY)) != CUPTI_SUCCESS) note("enable memcpy", r);
  calibrate();
  return true;
}

#ifdef _WIN32
HMODULE load_cupti() {
  if (const char* p = std::getenv("WZ_CUPTI_DLL"); p && *p) return LoadLibraryExA(p, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
  const char* cuda = std::getenv("CUDA_PATH");
  if (!cuda || !*cuda) return nullptr;
  const std::string dir = std::string(cuda) + "\\extras\\CUPTI\\lib64\\";
  WIN32_FIND_DATAA found{};
  HANDLE h = FindFirstFileA((dir + "cupti64_*.dll").c_str(), &found);
  if (h == INVALID_HANDLE_VALUE) return nullptr;
  std::string best;
  do {
    if (std::string(found.cFileName) > best) best = found.cFileName;  // the newest version sorts last
  } while (FindNextFileA(h, &found));
  FindClose(h);
  return LoadLibraryExA((dir + best).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
}

template <class F>
void find(HMODULE m, F& f, const char* name) {
  f = reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(m, name)));
}

DWORD WINAPI flusher(void*) {
  for (;;) {
    Sleep(100);
    flush_and_write();
  }
}

bool g_started = false;
#endif

}  // namespace

#ifdef _WIN32
extern "C" __declspec(dllexport) int InitializeInjection(void) {
  const HMODULE m = load_cupti();
  if (!m) {
    g_errors = "CUPTI not found (set WZ_CUPTI_DLL, or install the CUDA toolkit with CUPTI)";
    std::lock_guard<std::mutex> lock(g_mu);
    write_summary();
    return 1;
  }
  find(m, g_cupti.register_callbacks, "cuptiActivityRegisterCallbacks");
  find(m, g_cupti.enable, "cuptiActivityEnable");
  find(m, g_cupti.next_record, "cuptiActivityGetNextRecord");
  find(m, g_cupti.dropped, "cuptiActivityGetNumDroppedRecords");
  find(m, g_cupti.flush_all, "cuptiActivityFlushAll");
  find(m, g_cupti.timestamp, "cuptiGetTimestamp");
  find(m, g_cupti.result_string, "cuptiGetResultString");
  if (!g_cupti.register_callbacks || !g_cupti.enable || !g_cupti.next_record || !g_cupti.flush_all) {
    g_errors = "CUPTI lacks the Activity API";
    std::lock_guard<std::mutex> lock(g_mu);
    write_summary();
    return 1;
  }
  start();
  g_started = true;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    write_summary();
  }
  if (HANDLE t = CreateThread(nullptr, 0, flusher, nullptr, 0, nullptr)) CloseHandle(t);
  else g_errors = "no flush thread: only what was flushed by the end is counted";
  return 1;
}

BOOL WINAPI DllMain(HINSTANCE, DWORD why, LPVOID) {
  // Process exit: the flush thread is gone, and CUPTI must not be called here. Write what was flushed, unless the
  // thread was ended while it held the lock.
  if (why == DLL_PROCESS_DETACH && g_started && g_mu.try_lock()) {
    write_summary();
    g_mu.unlock();
  }
  return TRUE;
}
#else
extern "C" __attribute__((visibility("default"))) int InitializeInjection(void) {
  g_cupti.register_callbacks = cuptiActivityRegisterCallbacks;
  g_cupti.enable = cuptiActivityEnable;
  g_cupti.next_record = cuptiActivityGetNextRecord;
  g_cupti.dropped = cuptiActivityGetNumDroppedRecords;
  g_cupti.flush_all = cuptiActivityFlushAll;
  g_cupti.timestamp = cuptiGetTimestamp;
  g_cupti.result_string = cuptiGetResultString;
  start();
  std::atexit([] {
    cuptiActivityFlushAll(CUPTI_ACTIVITY_FLAG_FLUSH_FORCED);
    std::lock_guard<std::mutex> lock(g_mu);
    write_summary();
  });
  return 1;
}
#endif
