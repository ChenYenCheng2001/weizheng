// Network: system-wide byte counters from /proc/net/dev (per-process needs eBPF; see BACKLOG).

#include "collector.hpp"

namespace wz {
namespace {

constexpr std::string_view kOwn[] = {"network.rx.bytes", "network.tx.bytes"};

std::optional<std::pair<double, double>> read_net() {
  auto s = read_file("/proc/net/dev");
  if (!s) return std::nullopt;
  std::istringstream in(*s);
  std::string line;
  double rx = 0, tx = 0;
  while (std::getline(in, line)) {
    const auto colon = line.find(':');
    if (colon == std::string::npos) continue;
    std::string ifname = line.substr(0, colon);
    ifname.erase(0, ifname.find_first_not_of(' '));
    if (ifname == "lo") continue;
    std::istringstream f(line.substr(colon + 1));
    double v[9];
    for (double& x : v) f >> x;
    if (!f) continue;
    rx += v[0];
    tx += v[8];
  }
  return std::pair{rx, tx};
}

class NetworkCollector final : public Collector {
 public:
  std::string_view name() const override { return "network"; }
  std::span<const std::string_view> metrics() const override { return kOwn; }
  void start(const Context&) override { begin_ = read_net(); }
  void finish(const Context&, Output& out) override {
    const auto end = read_net();
    if (!begin_ || !end) {
      for (auto m : kOwn) out.missing(std::string(m), Status::Unsupported, "/proc/net/dev unreadable");
      return;
    }
    out.put("network.rx.bytes", end->first - begin_->first);
    out.put("network.tx.bytes", end->second - begin_->second);
  }

 private:
  std::optional<std::pair<double, double>> begin_;
};

}  // namespace

CollectorPtr make_network_collector() { return std::make_unique<NetworkCollector>(); }

}  // namespace wz
