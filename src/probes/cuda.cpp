// CUPTI injection probe, loaded by the CUDA driver via CUDA_INJECTION64_PATH.
// Records kernels and memcpys through the Activity API, aggregates them in-process,
// and writes one text summary per process at exit (plus a bounded timeline).
// CUPTI is opened at run time, not linked: the one next to the program's CUDA runtime if there is one, so a probe built
// once runs with CUPTI 12 or 13, from a CUDA toolkit or from pip (PyTorch).

#include <cupti.h>
#include <dirent.h>
#include <dlfcn.h>
#include <link.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <string_view>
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
std::string g_errors, g_cupti_path;

struct Cupti {  // the CUPTI functions used, from whichever libcupti was found
  decltype(&cuptiActivityRegisterCallbacks) register_callbacks = nullptr;
  decltype(&cuptiActivityEnable) enable = nullptr;
  decltype(&cuptiActivityGetNextRecord) next_record = nullptr;
  decltype(&cuptiActivityGetNumDroppedRecords) dropped_records = nullptr;
  decltype(&cuptiActivityFlushAll) flush_all = nullptr;
  decltype(&cuptiGetResultString) result_string = nullptr;
  decltype(&cuptiGetTimestamp) timestamp = nullptr;
} g_api;

const char* copy_kind(unsigned k) {
  static const char* n[] = {"unknown", "HtoD", "DtoH", "HtoA", "AtoH", "AtoA", "AtoD", "DtoA", "DtoD", "HtoH", "PtoP"};
  return k < 11 ? n[k] : "unknown";
}

void note(const char* what, CUptiResult r) {
  const char* s = nullptr;
  if (g_api.result_string) g_api.result_string(r, &s);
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
  while (g_api.next_record(buf, valid, &rec) == CUPTI_SUCCESS) {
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
  if (g_api.dropped_records(ctx, stream, &dropped) == CUPTI_SUCCESS) g_dropped += dropped;
  std::free(buf);
}

void report() {
  if (g_api.flush_all) g_api.flush_all(CUPTI_ACTIVITY_FLAG_FLUSH_FORCED);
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
  if (!g_cupti_path.empty()) std::fprintf(f, "cupti %s\n", g_cupti_path.c_str());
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

void* open_cupti_file(const std::string& path) {
  void* h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (h) g_cupti_path = path;
  return h;
}

void* open_cupti_in(const std::string& dir) {  // libcupti.so* in dir, the highest version first
  DIR* d = opendir(dir.c_str());
  if (!d) return nullptr;
  std::vector<std::string> names;
  while (const dirent* e = readdir(d))
    if (std::string_view(e->d_name).starts_with("libcupti.so")) names.emplace_back(e->d_name);
  closedir(d);
  std::sort(names.rbegin(), names.rend());
  for (const auto& n : names)
    if (void* h = open_cupti_file(dir + "/" + n)) return h;
  return nullptr;
}

int runtime_dirs(dl_phdr_info* info, size_t, void* data) {  // where the program's CUDA runtime was loaded from
  const std::string_view p = info->dlpi_name ? info->dlpi_name : "";
  const auto slash = p.rfind('/');
  if (slash != std::string_view::npos && p.substr(slash + 1).starts_with("libcudart.so"))
    static_cast<std::vector<std::string>*>(data)->emplace_back(p.substr(0, slash));
  return 0;
}

void* open_cupti() {
  if (const char* f = std::getenv("WZ_CUPTI"); f && *f) return open_cupti_file(f);
  std::vector<std::string> dirs, runtime;
  dl_iterate_phdr(runtime_dirs, &runtime);
  for (const auto& d : runtime)  // toolkit lib64 and extras/CUPTI; pip: nvidia/cuda_runtime/lib -> nvidia/cuda_cupti/lib
    for (const char* rel : {"", "/../extras/CUPTI/lib64", "/../../cuda_cupti/lib"}) dirs.push_back(d + rel);
  for (const char* var : {"CUDA_HOME", "CUDA_PATH"})
    if (const char* v = std::getenv(var); v && *v)
      for (const char* rel : {"/extras/CUPTI/lib64", "/lib64"}) dirs.push_back(v + std::string(rel));
  for (const char* d : {"/usr/local/cuda/extras/CUPTI/lib64", "/usr/local/cuda/lib64", "/opt/cuda/extras/CUPTI/lib64",
                        "/opt/cuda/lib64"})
    dirs.emplace_back(d);
  for (const auto& d : dirs)
    if (void* h = open_cupti_in(d)) return h;
  for (const char* n : {"libcupti.so", "libcupti.so.13", "libcupti.so.12"})  // LD_LIBRARY_PATH, ld.so.cache
    if (void* h = open_cupti_file(n)) return h;
  return nullptr;
}

template <class F>
bool load(void* h, F& f, const char* name) {
  f = reinterpret_cast<F>(dlsym(h, name));
  return f != nullptr;
}

}  // namespace

extern "C" __attribute__((visibility("default"))) int InitializeInjection(void) {
  std::atexit(report);
  void* h = open_cupti();
  if (!h) {
    g_errors = "libcupti not found (CUDA toolkit: extras/CUPTI/lib64; pip: nvidia-cuda-cupti-cu12); set WZ_CUPTI to its path";
    return 1;
  }
  if (!(load(h, g_api.register_callbacks, "cuptiActivityRegisterCallbacks") && load(h, g_api.enable, "cuptiActivityEnable") &&
        load(h, g_api.next_record, "cuptiActivityGetNextRecord") &&
        load(h, g_api.dropped_records, "cuptiActivityGetNumDroppedRecords") &&
        load(h, g_api.flush_all, "cuptiActivityFlushAll") && load(h, g_api.result_string, "cuptiGetResultString") &&
        load(h, g_api.timestamp, "cuptiGetTimestamp"))) {
    g_errors = g_cupti_path + " lacks a function the probe needs";
    g_api = {};
    return 1;
  }
  CUptiResult r;
  if ((r = g_api.register_callbacks(on_request, on_complete)) != CUPTI_SUCCESS) note("register", r);
  if ((r = g_api.enable(CUPTI_ACTIVITY_KIND_CONCURRENT_KERNEL)) != CUPTI_SUCCESS) note("enable kernel", r);
  if ((r = g_api.enable(CUPTI_ACTIVITY_KIND_MEMCPY)) != CUPTI_SUCCESS) note("enable memcpy", r);
  // Calibrate CUPTI's clock against CLOCK_MONOTONIC with the tightest bracket.
  long long best = -1;
  for (int i = 0; i < 8; ++i) {
    const long long a = mono_ns();
    uint64_t ts = 0;
    g_api.timestamp(&ts);
    const long long b = mono_ns();
    if (best < 0 || b - a < best) {
      best = b - a;
      g_cal_cupti = ts;
      g_cal_mono = a + (b - a) / 2;
    }
  }
  return 1;
}
