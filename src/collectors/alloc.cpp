// Heap activity (deep 'alloc') from the allocation probe: LD_PRELOAD of src/probes/allocator.cpp on Linux,
// src/probes/heap_windows.cpp added to the program's imports on Windows. Both write the same summary per process.

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <map>

#include "collector.hpp"

namespace wz {
namespace {

constexpr std::string_view kAlloc[] = {"memory.alloc.count",    "memory.alloc.bytes",  "memory.alloc.frees",
                                       "memory.alloc.live_peak", "memory.alloc.leaked", "memory.alloc.bucket.count"};

class AllocCollector final : public Collector {
 public:
  std::string_view name() const override { return "alloc"; }
  bool deep() const override { return true; }
  std::span<const std::string_view> metrics() const override { return kAlloc; }

  void prepare(std::vector<std::string>& env, const Context& ctx) override {
#ifdef _WIN32
    lib_ = ctx.probe_lib_dir + "/wz_heap.dll";
#else
    lib_ = ctx.probe_lib_dir + "/libwz_alloc.so";
#endif
    if (!std::filesystem::exists(lib_)) {
      missing_ = "probe library not found: " + lib_;
      return;
    }
#ifdef _WIN32
    set_env(env, "WZ_INJECT_DLL", lib_);  // read by the Windows launcher, which adds the DLL to the program's imports
#else
    set_env(env, "LD_PRELOAD", lib_, true);
#endif
    set_env(env, "WZ_PROBE_DIR", ctx.probe_dir);
  }

  void finish(const Context& ctx, Output& out) override {
    if (!missing_.empty()) {
      for (auto m : kAlloc) out.missing(std::string(m), Status::Unsupported, missing_);
      return;
    }
    double count = 0, bytes = 0, frees = 0, peak = 0, live = 0;
    int unhooked = 0;  // Windows: processes where the probe loaded but could not hook the heap functions
    std::map<int, double> buckets;
    int files = 0;
    for (const auto& e : std::filesystem::directory_iterator(ctx.probe_dir)) {
      if (e.path().filename().string().rfind("alloc.", 0) != 0) continue;
      auto s = read_file(e.path().string());
      // Windows: the counters as the probe kept them in a file mapping (src/probes/heap_windows.cpp).
      if (s && s->size() >= 8 * 73 && s->compare(0, 8, "wzalloc1") == 0) {
        auto at = [&](int i) {
          int64_t v = 0;
          std::memcpy(&v, s->data() + 8 * i, 8);
          return static_cast<double>(v);
        };
        ++files;
        count += at(2);
        bytes += at(3);
        frees += at(4);
        peak += at(5);
        live += std::max(0.0, at(6));
        if (at(7) == 0) ++unhooked;
        for (int k = 0; k < 64; ++k) buckets[k] += at(9 + k);
        continue;
      }
      if (!s || s->rfind("wz-alloc 1", 0) != 0) continue;
      ++files;
      std::istringstream in(*s);
      std::string key;
      double v;
      while (in >> key) {
        if (key == "bucket") {
          int k;
          in >> k >> v;
          buckets[k] += v;
          continue;
        }
        if (!(in >> v)) break;
        if (key == "count") count += v;
        else if (key == "bytes") bytes += v;
        else if (key == "frees") frees += v;
        else if (key == "live_peak") peak += v;
        else if (key == "live_end") live += v;
        else if (key == "hooked" && v == 0) ++unhooked;
      }
    }
    if (files > 0 && unhooked == files) {
      for (auto m : kAlloc) out.missing(std::string(m), Status::Error, "the probe loaded but could not hook the heap functions");
      return;
    }
    if (files == 0) {
      for (auto m : kAlloc)
#ifdef _WIN32
        out.missing(std::string(m), Status::Unknown, "no probe output: the program was not started with it");
#else
        out.missing(std::string(m), Status::Unknown,
                    "no probe output: static or setuid binary, custom allocator, or exit without atexit");
#endif
      return;
    }
#ifdef _WIN32
    const std::string note = std::to_string(files) + " process(es) reported; on Windows only the started process, not its children";
#else
    const std::string note = std::to_string(files) + " process(es) reported";
#endif
    for (auto [m, v] : {std::pair{"memory.alloc.count", count}, {"memory.alloc.bytes", bytes},
                        {"memory.alloc.frees", frees}, {"memory.alloc.live_peak", peak}, {"memory.alloc.leaked", live}}) {
      out.put(m, v);
      out.metrics.back().reason = note;
    }
    bool any = false;
    for (auto [k, n] : buckets) {
      if (n <= 0) continue;
      const NodeRef ref{"alloc_bucket", "2^" + std::to_string(k)};
      out.node(ref, "<= " + std::to_string(1ULL << std::min(k, 62)) + " B");
      out.put("memory.alloc.bucket.count", n, ref);
      any = true;
    }
    if (!any) out.missing("memory.alloc.bucket.count", Status::Unknown, "no allocations recorded");
  }

 private:
  std::string lib_, missing_;
};

}  // namespace

CollectorPtr make_alloc_collector() { return std::make_unique<AllocCollector>(); }

}  // namespace wz
