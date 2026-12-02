// Memory: exact peak RSS and faults from rusage, sampled RSS/swap from procfs,
// The heap probe (deep 'alloc') is read in alloc.cpp.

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
}  // namespace

CollectorPtr make_memory_collector() { return std::make_unique<MemoryCollector>(); }

}  // namespace wz
