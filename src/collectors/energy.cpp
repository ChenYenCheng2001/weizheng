// Energy: RAPL package counter (powercap) and NVML device energy, as start/end deltas.

#include <cerrno>
#include <cstring>
#include <fstream>

#include "collector.hpp"
#include "nvml.hpp"
#ifdef _WIN32
#include "../perf_windows.hpp"
#endif

namespace wz {
namespace {

constexpr std::string_view kOwn[] = {"energy.cpu.package", "energy.gpu"};
constexpr const char* kRapl = "/sys/class/powercap/intel-rapl:0";

struct RaplRead {
  std::optional<double> uj;
  Status status = Status::Ok;
  std::string reason;
};

RaplRead read_rapl(const std::string& file) {
#ifdef _WIN32
  if (const auto j = package_energy_joules(); j && file == "energy_uj") return {*j * 1e6, Status::Ok, {}};
  return {std::nullopt, Status::Unsupported, "this machine reports no RAPL package to the Energy Meter counters"};
#else
  std::ifstream f(std::string(kRapl) + "/" + file);
  if (!f) {
    const int e = errno;
    if (e == EACCES || e == EPERM) return {std::nullopt, Status::Denied, "RAPL energy_uj is root-only on this system"};
    return {std::nullopt, Status::Unsupported, "no RAPL powercap interface"};
  }
  double v = 0;
  f >> v;
  if (!f) return {std::nullopt, Status::Error, "unreadable RAPL counter"};
  return {v, Status::Ok, {}};
#endif
}

class EnergyCollector final : public Collector {
 public:
  std::string_view name() const override { return "energy"; }
  std::span<const std::string_view> metrics() const override { return kOwn; }

  void start(const Context&) override {
    rapl0_ = read_rapl("energy_uj");
    Nvml& nv = Nvml::get();
    if (!nv.ok || !nv.energy) return;
    gpu0_.resize(nv.devs.size());
    gpu_rc_.assign(nv.devs.size(), 0);
    for (std::size_t i = 0; i < nv.devs.size(); ++i) {
      unsigned long long mj = 0;
      gpu_rc_[i] = nv.energy(nv.devs[i], &mj);
      if (gpu_rc_[i] == kNvmlSuccess) gpu0_[i] = mj;
    }
  }

  void finish(const Context&, Output& out) override {
    if (!rapl0_.uj) {
      out.missing("energy.cpu.package", rapl0_.status, rapl0_.reason);
    } else {
      const RaplRead end = read_rapl("energy_uj");
      double d = end.uj.value_or(*rapl0_.uj) - *rapl0_.uj;
      if (d < 0)
        if (auto range = read_rapl("max_energy_range_uj"); range.uj) d += *range.uj;  // counter wrapped
      if (end.uj && d == 0) out.missing("energy.cpu.package", Status::Unknown, "counter not updated during the run");
      else if (end.uj) out.put("energy.cpu.package", d / 1e6);
      else out.missing("energy.cpu.package", end.status, end.reason);
    }
    Nvml& nv = Nvml::get();
    if (!nv.ok || !nv.energy) {
      out.missing("energy.gpu", Status::Unsupported, nv.ok ? "NVML has no energy counter" : nv.error);
      return;
    }
    for (std::size_t i = 0; i < nv.devs.size(); ++i) {
      const NodeRef node = device_node(static_cast<unsigned>(i));
      unsigned long long mj = 0;
      const int rc = gpu_rc_[i] ? gpu_rc_[i] : nv.energy(nv.devs[i], &mj);
      if (rc == kNvmlSuccess) out.put("energy.gpu", static_cast<double>(mj - gpu0_[i]) / 1000.0, node);
      else out.missing("energy.gpu", rc == kNvmlNotSupported ? Status::Unsupported : Status::Error, nv.err(rc), node);
    }
  }

 private:
  RaplRead rapl0_;
  std::vector<unsigned long long> gpu0_;
  std::vector<int> gpu_rc_;
};

}  // namespace

CollectorPtr make_energy_collector() { return std::make_unique<EnergyCollector>(); }

}  // namespace wz
