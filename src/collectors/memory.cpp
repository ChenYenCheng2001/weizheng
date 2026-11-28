// Memory: exact peak RSS and faults from rusage, sampled RSS/swap from procfs,
// and (deep 'alloc') heap activity from the LD_PRELOAD allocator probe.

#include <dirent.h>

#include <algorithm>
#include <climits>
#include <filesystem>
#include <map>

#include "collector.hpp"

namespace wz {
namespace {

constexpr std::string_view kMem[] = {"memory.rss.peak",         "memory.rss.sampled_max",    "memory.rss.sampled_mean",
                                     "memory.swap.sampled_max", "memory.page_faults",        "memory.page_faults.major",
                                     "memory.page_faults.minor", "memory.system.total",      "memory.system.available.min"};

class MemoryCollector final : public Collector {
 public:
  std::string_view name() const override { return "memory"; }
  std::span<const std::string_view> metrics() const override { return kMem; }

  void start(const Context&) override {
    if (auto m = read_file("/proc/meminfo")) total_ = kb_field(*m, "MemTotal");
  }

  void sample(const Context& ctx, int64_t t) override {
    if (auto m = read_file("/proc/meminfo"))
      if (auto a = kb_field(*m, "MemAvailable")) avail_min_ = std::min(avail_min_, *a);
    if (ctx.final) return;  // a zombie has no address space left
    uint64_t rss = 0, swap = 0;
    bool any = false;
    for (const Proc& p : ctx.tree) {
      auto s = read_file("/proc/" + std::to_string(p.pid) + "/status");
      if (!s) continue;
      if (auto v = kb_field(*s, "VmRSS")) {
        rss += *v;
        any = true;
      }
      if (auto v = kb_field(*s, "VmSwap")) swap += *v;
    }
    if (!any) return;
    ++n_;
    rss_max_ = std::max(rss_max_, rss);
    rss_sum_ += static_cast<double>(rss);
    swap_max_ = std::max(swap_max_, swap);
    series_.push_back({t, static_cast<double>(rss)});
  }

  void finish(const Context& ctx, Output& out) override {
    out.put("memory.rss.peak", static_cast<double>(ctx.ru.ru_maxrss) * 1024.0);
    const auto maj = static_cast<double>(ctx.ru.ru_majflt), min = static_cast<double>(ctx.ru.ru_minflt);
    out.put("memory.page_faults", maj + min);
    out.put("memory.page_faults.major", maj);
    out.put("memory.page_faults.minor", min);
    if (total_) out.put("memory.system.total", static_cast<double>(*total_));
    else out.missing("memory.system.total", Status::Unsupported, "/proc/meminfo unreadable");
    if (avail_min_ != UINT64_MAX) out.put("memory.system.available.min", static_cast<double>(avail_min_));
    else out.missing("memory.system.available.min", Status::Unsupported, "/proc/meminfo has no MemAvailable");
    if (n_ > 0) {
      out.put("memory.rss.sampled_max", static_cast<double>(rss_max_), {}, n_);
      out.put("memory.rss.sampled_mean", rss_sum_ / static_cast<double>(n_), {}, n_);
      out.put("memory.swap.sampled_max", static_cast<double>(swap_max_), {}, n_);
      for (auto [t, v] : series_) out.sample("memory.rss", t, v);
    } else {
      for (auto m : {"memory.rss.sampled_max", "memory.rss.sampled_mean", "memory.swap.sampled_max"})
        out.missing(m, Status::Unknown, "no sample: target ended within the first interval");
    }
  }

 private:
  std::optional<uint64_t> total_;
  uint64_t avail_min_ = UINT64_MAX;
  int64_t n_ = 0;
  uint64_t rss_max_ = 0, swap_max_ = 0;
  double rss_sum_ = 0;
  std::vector<std::pair<int64_t, double>> series_;
};

// ---- deep 'alloc' ----
constexpr std::string_view kAlloc[] = {"memory.alloc.count",    "memory.alloc.bytes",  "memory.alloc.frees",
                                       "memory.alloc.live_peak", "memory.alloc.leaked", "memory.alloc.bucket.count"};

class AllocCollector final : public Collector {
 public:
  std::string_view name() const override { return "alloc"; }
  bool deep() const override { return true; }
  std::span<const std::string_view> metrics() const override { return kAlloc; }

  void prepare(std::vector<std::string>& env, const Context& ctx) override {
    lib_ = ctx.probe_lib_dir + "/libwz_alloc.so";
    if (!std::filesystem::exists(lib_)) {
      missing_ = "probe library not found: " + lib_;
      return;
    }
    set_env(env, "LD_PRELOAD", lib_, true);
    set_env(env, "WZ_PROBE_DIR", ctx.probe_dir);
  }

  void finish(const Context& ctx, Output& out) override {
    if (!missing_.empty()) {
      for (auto m : kAlloc) out.missing(std::string(m), Status::Unsupported, missing_);
      return;
    }
    double count = 0, bytes = 0, frees = 0, peak = 0, live = 0;
    std::map<int, double> buckets;
    int files = 0;
    for (const auto& e : std::filesystem::directory_iterator(ctx.probe_dir)) {
      if (e.path().filename().string().rfind("alloc.", 0) != 0) continue;
      auto s = read_file(e.path().string());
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
      }
    }
    if (files == 0) {
      for (auto m : kAlloc)
        out.missing(std::string(m), Status::Unknown,
                    "no probe output: static or setuid binary, custom allocator, or exit without atexit");
      return;
    }
    const std::string note = std::to_string(files) + " process(es) reported";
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

CollectorPtr make_memory_collector() { return std::make_unique<MemoryCollector>(); }
CollectorPtr make_alloc_collector() { return std::make_unique<AllocCollector>(); }

}  // namespace wz
