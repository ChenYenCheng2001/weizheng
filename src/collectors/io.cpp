// I/O accounting. A zombie's /proc/<pid>/io is not readable, but reaping folds the child's
// counters (its own plus every descendant it reaped) into the reaper: the reaper (wz, or the
// spawner that forked the target) reads /proc/self/io right before and after wait4() and wz
// subtracts the cost of one read. Descendants still alive at exit (orphans) are read directly.

#include <map>

#include "collector.hpp"

namespace wz {
namespace {

constexpr std::string_view kOwn[] = {"io.read.bytes",  "io.read.chars",  "io.read.syscalls",
                                     "io.write.bytes", "io.write.chars", "io.write.syscalls"};
// metric id -> /proc/<pid>/io key
constexpr std::pair<std::string_view, std::string_view> kMap[] = {
    {"io.read.bytes", "read_bytes"},   {"io.read.chars", "rchar"},  {"io.read.syscalls", "syscr"},
    {"io.write.bytes", "write_bytes"}, {"io.write.chars", "wchar"}, {"io.write.syscalls", "syscw"}};

using IoMap = std::map<std::string, double>;

IoMap parse(const std::string& s) {
  IoMap m;
  std::istringstream in(s);
  std::string key;
  double v;
  while (in >> key >> v) {
    if (!key.empty() && key.back() == ':') key.pop_back();
    m[key] = v;
  }
  return m;
}

class IoCollector final : public Collector {
 public:
  std::string_view name() const override { return "io"; }
  std::span<const std::string_view> metrics() const override { return kOwn; }

  void sample(const Context& ctx, int64_t) override {
    if (!ctx.final) return;
    for (const Proc& p : ctx.tree) {
      if (p.pid == ctx.root) continue;
      if (auto s = read_file("/proc/" + std::to_string(p.pid) + "/io")) {
        for (auto& [k, v] : parse(*s)) orphans_[k] += v;
        ++procs_;
      }
    }
  }

  void finish(const Context& ctx, Output& out) override {
    const IoMap c0 = parse(ctx.self_io[0]), c1 = parse(ctx.self_io[1]), a = parse(ctx.self_io[2]),
                b = parse(ctx.self_io[3]);
    if (b.empty()) {
      for (auto m : kOwn)
        out.missing(std::string(m), Status::Unsupported, "/proc/self/io unavailable (CONFIG_TASK_IO_ACCOUNTING off)");
      return;
    }
    for (auto [metric, key] : kMap) {
      const std::string k(key);
      auto at = [&](const IoMap& m) {
        auto it = m.find(k);
        return it == m.end() ? 0.0 : it->second;
      };
      if (!b.count(k)) {
        out.missing(std::string(metric), Status::Unsupported, "field missing in /proc/self/io");
        continue;
      }
      const double v = at(b) - at(a) - (at(c1) - at(c0)) + at(orphans_);
      out.put(std::string(metric), v < 0 ? 0 : v, {}, 1 + procs_);
    }
  }

 private:
  IoMap orphans_;
  int64_t procs_ = 0;
};

}  // namespace

CollectorPtr make_io_collector() { return std::make_unique<IoCollector>(); }

}  // namespace wz
