// CPU time: exact totals from rusage, per-interval core usage from procfs.

#include <unistd.h>

#include <algorithm>

#include "collector.hpp"

namespace wz {
namespace {

double tv_s(const timeval& tv) { return static_cast<double>(tv.tv_sec) + static_cast<double>(tv.tv_usec) / 1e6; }

constexpr std::string_view kOwn[] = {"time.cpu", "time.cpu.user", "time.cpu.system", "cpu.cores.mean",
                                     "cpu.cores.sampled_max"};

class CpuCollector final : public Collector {
 public:
  std::string_view name() const override { return "cpu"; }
  std::span<const std::string_view> metrics() const override { return kOwn; }

  void sample(const Context& ctx, int64_t t) override {
    if (ctx.final) return;
    // Live processes plus time of reaped descendants (folded into cutime/cstime of their parent).
    uint64_t ticks = 0;
    for (const Proc& p : ctx.tree)
      if (auto st = read_stat(p.pid)) ticks += st->utime + st->stime + st->cutime + st->cstime;
    if (have_last_ && t > last_t_ && ticks >= last_ticks_) {
      const double cores = static_cast<double>(ticks - last_ticks_) / hz_ / (static_cast<double>(t - last_t_) / 1e9);
      max_cores_ = std::max(max_cores_, cores);
      ++intervals_;
      series_.push_back({t, cores});
    }
    have_last_ = true;
    last_t_ = t;
    last_ticks_ = ticks;
  }

  void finish(const Context& ctx, Output& out) override {
    const double user = tv_s(ctx.ru.ru_utime), sys = tv_s(ctx.ru.ru_stime);
    out.put("time.cpu", user + sys);
    out.put("time.cpu.user", user);
    out.put("time.cpu.system", sys);
    if (ctx.wall_ns > 0) out.put("cpu.cores.mean", (user + sys) / (static_cast<double>(ctx.wall_ns) / 1e9));
    if (intervals_ > 0) {
      out.put("cpu.cores.sampled_max", max_cores_, {}, intervals_);
      out.metrics.back().error = 1.0 / hz_ / (static_cast<double>(ctx.interval_ns) / 1e9);  // one tick per interval
      for (auto [t, v] : series_) out.sample("cpu.cores", t, v);
    } else {
      out.missing("cpu.cores.sampled_max", Status::Unknown, "target ended before two samples (raise duration or lower --interval)");
    }
  }

 private:
  double hz_ = static_cast<double>(sysconf(_SC_CLK_TCK));
  bool have_last_ = false;
  int64_t last_t_ = 0;
  uint64_t last_ticks_ = 0;
  double max_cores_ = 0;
  int64_t intervals_ = 0;
  std::vector<std::pair<int64_t, double>> series_;
};

}  // namespace

CollectorPtr make_cpu_collector() { return std::make_unique<CpuCollector>(); }

}  // namespace wz
