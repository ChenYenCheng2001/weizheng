// CUPTI injection probe, loaded by the CUDA driver via CUDA_INJECTION64_PATH.
// Records kernels and memcpys through the Activity API, aggregates them in-process,
// and writes one text summary per process at exit (plus a bounded timeline).

#include <cupti.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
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
long long g_cal_mono = 0;
std::string g_errors;

const char* copy_kind(unsigned k) {
  static const char* n[] = {"unknown", "HtoD", "DtoH", "HtoA", "AtoH", "AtoA", "AtoD", "DtoA", "DtoD", "HtoH", "PtoP"};
  return k < 11 ? n[k] : "unknown";
}

void note(const char* what, CUptiResult r) {
  const char* s = nullptr;
  cuptiGetResultString(r, &s);
  g_errors += std::string(g_errors.empty() ? "" : "; ") + what + ": " + (s ? s : "?");
}

long long mono_ns() {
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<long long>(ts.tv_sec) * 1'000'000'000 + ts.tv_nsec;
}

void CUPTIAPI on_request(uint8_t** buf, size_t* size, size_t* max_records) {
  *buf = static_cast<uint8_t*>(std::aligned_alloc(8, kBufSize));
  *size = *buf ? kBufSize : 0;
  *max_records = 0;
}

void CUPTIAPI on_complete(CUcontext ctx, uint32_t stream, uint8_t* buf, size_t, size_t valid) {
  std::lock_guard<std::mutex> lock(g_mu);
  CUpti_Activity* rec = nullptr;
  while (cuptiActivityGetNextRecord(buf, valid, &rec) == CUPTI_SUCCESS) {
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
  if (cuptiActivityGetNumDroppedRecords(ctx, stream, &dropped) == CUPTI_SUCCESS) g_dropped += dropped;
  std::free(buf);
}

void report() {
  cuptiActivityFlushAll(CUPTI_ACTIVITY_FLAG_FLUSH_FORCED);
  const char* dir = std::getenv("WZ_PROBE_DIR");
  if (!dir || !*dir) return;
  std::lock_guard<std::mutex> lock(g_mu);
  std::sort(g_intervals.begin(), g_intervals.end());
  unsigned long long active = 0, cur_s = 0, cur_e = 0;
  for (auto [s, e] : g_intervals) {
    if (s > cur_e) {
      active += cur_e - cur_s;
      cur_s = s;
      cur_e = e;
    } else {
      cur_e = std::max(cur_e, e);
    }
  }
  active += cur_e - cur_s;
  const std::string path = std::string(dir) + "/cuda." + std::to_string(getpid());
  FILE* f = std::fopen(path.c_str(), "w");
  if (!f) return;
  std::fprintf(f, "wz-cuda 1\ncalib %llu %lld\n", g_cal_cupti, g_cal_mono);
  for (const auto& [name, s] : g_kernels) std::fprintf(f, "kernel %llu %llu %llu %llu %s\n", s.count, s.ns, s.min, s.max, name.c_str());
  for (unsigned k = 0; k < 11; ++k)
    if (g_copies[k].count)
      std::fprintf(f, "memcpy %s %llu %llu %llu\n", copy_kind(k), g_copies[k].count, g_copies[k].bytes, g_copies[k].ns);
  std::fprintf(f, "active %llu\n", active);
  if (g_intervals.size() >= kMaxIntervals) std::fprintf(f, "error interval cap reached; active time is a lower bound\n");
  std::fprintf(f, "dropped %llu\n", g_dropped);
  for (const auto& s : g_spans) std::fprintf(f, "span %c %llu %llu %s\n", s.kind, s.start, s.end, s.name.c_str());
  if (!g_errors.empty()) std::fprintf(f, "error %s\n", g_errors.c_str());
  std::fclose(f);
}

}  // namespace

extern "C" __attribute__((visibility("default"))) int InitializeInjection(void) {
  CUptiResult r;
  if ((r = cuptiActivityRegisterCallbacks(on_request, on_complete)) != CUPTI_SUCCESS) note("register", r);
  if ((r = cuptiActivityEnable(CUPTI_ACTIVITY_KIND_CONCURRENT_KERNEL)) != CUPTI_SUCCESS) note("enable kernel", r);
  if ((r = cuptiActivityEnable(CUPTI_ACTIVITY_KIND_MEMCPY)) != CUPTI_SUCCESS) note("enable memcpy", r);
  // Calibrate CUPTI's clock against CLOCK_MONOTONIC with the tightest bracket.
  long long best = -1;
  for (int i = 0; i < 8; ++i) {
    const long long a = mono_ns();
    uint64_t ts = 0;
    cuptiGetTimestamp(&ts);
    const long long b = mono_ns();
    if (best < 0 || b - a < best) {
      best = b - a;
      g_cal_cupti = ts;
      g_cal_mono = a + (b - a) / 2;
    }
  }
  std::atexit(report);
  return 1;
}
