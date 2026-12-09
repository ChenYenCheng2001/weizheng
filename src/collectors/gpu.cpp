// GPU: device memory, utilisation, power, clocks and throttling via NVML.

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>
#include <utility>

#include "collector.hpp"
#include "nvml.hpp"

namespace wz {

Nvml& Nvml::get() {
  static Nvml instance = [] {
    Nvml v;
#ifdef _WIN32
    HMODULE h = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);  // never from the working directory
    if (!h) {
      v.error = "NVML not available (nvml.dll)";
      return v;
    }
    auto find = [&](const char* s) { return reinterpret_cast<void*>(GetProcAddress(h, s)); };
#else
    void* h = dlopen("libnvidia-ml.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!h) {
      const char* e = dlerror();
      v.error = std::string("NVML not available (") + (e ? e : "libnvidia-ml.so.1") + ")";
      return v;
    }
    auto find = [&](const char* s) { return dlsym(h, s); };
#endif
    auto sym = [&](std::initializer_list<const char*> names) -> void* {
      for (const char* s : names)
        if (void* p = find(s)) return p;
      return nullptr;
    };
    auto init = reinterpret_cast<int (*)()>(sym({"nvmlInit_v2", "nvmlInit"}));
    auto count = reinterpret_cast<int (*)(unsigned*)>(sym({"nvmlDeviceGetCount_v2", "nvmlDeviceGetCount"}));
    auto handle =
        reinterpret_cast<int (*)(unsigned, Dev*)>(sym({"nvmlDeviceGetHandleByIndex_v2", "nvmlDeviceGetHandleByIndex"}));
    auto driver = reinterpret_cast<int (*)(char*, unsigned)>(sym({"nvmlSystemGetDriverVersion"}));
    v.err_str = reinterpret_cast<const char* (*)(int)>(sym({"nvmlErrorString"}));
    v.name = reinterpret_cast<int (*)(Dev, char*, unsigned)>(sym({"nvmlDeviceGetName"}));
    v.uuid = reinterpret_cast<int (*)(Dev, char*, unsigned)>(sym({"nvmlDeviceGetUUID"}));
    v.memory = reinterpret_cast<int (*)(Dev, NvmlMemory*)>(sym({"nvmlDeviceGetMemoryInfo"}));
    v.util = reinterpret_cast<int (*)(Dev, NvmlUtil*)>(sym({"nvmlDeviceGetUtilizationRates"}));
    v.power = reinterpret_cast<int (*)(Dev, unsigned*)>(sym({"nvmlDeviceGetPowerUsage"}));
    v.power_limit = reinterpret_cast<int (*)(Dev, unsigned*)>(sym({"nvmlDeviceGetEnforcedPowerLimit"}));
    v.temperature = reinterpret_cast<int (*)(Dev, int, unsigned*)>(sym({"nvmlDeviceGetTemperature"}));
    v.clock = reinterpret_cast<int (*)(Dev, int, unsigned*)>(sym({"nvmlDeviceGetClockInfo"}));
    v.energy = reinterpret_cast<int (*)(Dev, unsigned long long*)>(sym({"nvmlDeviceGetTotalEnergyConsumption"}));
    v.throttle = reinterpret_cast<int (*)(Dev, unsigned long long*)>(
        sym({"nvmlDeviceGetCurrentClocksEventReasons", "nvmlDeviceGetCurrentClocksThrottleReasons"}));
    v.procs = reinterpret_cast<int (*)(Dev, unsigned*, NvmlProc*)>(
        sym({"nvmlDeviceGetComputeRunningProcesses_v3", "nvmlDeviceGetComputeRunningProcesses_v2"}));
    if (!init || !count || !handle || !v.memory) {
      v.error = "NVML library lacks required symbols";
      return v;
    }
    if (int rc = init(); rc != kNvmlSuccess) {
      v.error = "nvmlInit failed: " + v.err(rc);
      return v;
    }
    unsigned n = 0;
    if (int rc = count(&n); rc != kNvmlSuccess) {
      v.error = "nvmlDeviceGetCount failed: " + v.err(rc);
      return v;
    }
    for (unsigned i = 0; i < n; ++i) {
      Dev d = nullptr;
      if (handle(i, &d) == kNvmlSuccess) v.devs.push_back(d);
    }
    if (driver) {
      char buf[96] = {};
      if (driver(buf, sizeof buf) == kNvmlSuccess) v.driver = buf;
    }
    v.ok = !v.devs.empty();
    if (!v.ok) v.error = "no NVIDIA GPU visible to NVML";
    return v;
  }();
  return instance;
}

std::string Nvml::err(int rc) const {
  if (err_str) return err_str(rc);
  return "NVML error " + std::to_string(rc);
}

namespace {

constexpr std::string_view kNvml[] = {
    "gpu.memory.used.sampled_max", "gpu.memory.used.baseline", "gpu.memory.used.delta_max",
    "gpu.memory.process.sampled_max", "gpu.memory.total",       "gpu.util.sampled_mean",
    "gpu.util.sampled_max",           "gpu.mem_util.sampled_mean", "gpu.power.sampled_mean",
    "gpu.power.limit",                "gpu.temp.sampled_max",   "gpu.clock.sm.sampled_mean",
    "gpu.throttle.ratio",             "gpu.others.sampled_max"};
constexpr std::string_view kWddm[] = {"gpu.process.memory.dedicated.sampled_max", "gpu.process.memory.shared.sampled_max",
                                      "gpu.process.engine.time"};
constexpr auto kOwn = [] {
  std::array<std::string_view, std::size(kNvml) + std::size(kWddm)> all{};
  std::size_t n = 0;
  for (auto m : kNvml) all[n++] = m;
  for (auto m : kWddm) all[n++] = m;
  return all;
}();

struct Acc {
  double sum = 0, max = -INFINITY;
  int64_t n = 0;
  int err = 0;  // last NVML error when a read failed
  void add(double v) {
    sum += v;
    max = std::max(max, v);
    ++n;
  }
};

constexpr unsigned long long kNotThrottled = 0x1 /*idle*/ | 0x2 /*app clocks*/ | 0x100 /*display clocks*/;

class GpuCollector final : public Collector {
 public:
  std::string_view name() const override { return "gpu"; }
  std::span<const std::string_view> metrics() const override { return kOwn; }

  void describe(nlohmann::json& env) override {
    Nvml& nv = Nvml::get();
    if (!nv.ok) return;
    env["nvidia_driver"] = nv.driver;
    auto& list = env["gpus"] = nlohmann::json::array();
    auto& ids = env["gpu_uuids"] = nlohmann::json::array();  // which cards, whatever their order
    for (auto* d : nv.devs) {
      char buf[96] = {}, id[96] = {};
      if (nv.name && nv.name(d, buf, sizeof buf) == kNvmlSuccess) list.push_back(buf);
      if (nv.uuid && nv.uuid(d, id, sizeof id) == kNvmlSuccess) ids.push_back(id);
    }
    for (const auto& [key, name] : {std::pair{"cuda_visible_devices", "CUDA_VISIBLE_DEVICES"}, std::pair{"cuda_device_order", "CUDA_DEVICE_ORDER"}})
      if (const char* v = std::getenv(name)) env[key] = v;  // which of them the program may use
  }

  void start(const Context&) override {
    Nvml& nv = Nvml::get();
    if (!nv.ok) return;
#ifndef _WIN32
    char link[64];
    const ssize_t n = readlink("/proc/self/ns/pid", link, sizeof link);
    // WSL runs a distribution in a namespace of its own, and its NVML gives the ids of that namespace (Ubuntu 24.04:
    // NVML 298 = NSpid 298). Containers inside it are neither.
    // The kernel says so even where the environment is cleared (env -i, CI): "6.6.87.2-microsoft-standard-WSL2".
    const std::string release = read_file("/proc/sys/kernel/osrelease").value_or("");
    const bool wsl = std::getenv("WSL_DISTRO_NAME") || release.find("microsoft") != std::string::npos ||
                     release.find("WSL") != std::string::npos;
    comparable_pids_ = (n > 0 && initial_pid_namespace({link, static_cast<std::size_t>(n)})) || wsl;
    wsl_ = wsl;
    self_ = static_cast<unsigned>(getpid());
#endif
    devs_.resize(nv.devs.size());
    for (std::size_t i = 0; i < nv.devs.size(); ++i) {
      NvmlMemory m{};
      if (nv.memory(nv.devs[i], &m) == kNvmlSuccess) {
        devs_[i].base = static_cast<double>(m.used);
        devs_[i].total = static_cast<double>(m.total);
      }
      unsigned mw = 0;
      if (nv.power_limit && nv.power_limit(nv.devs[i], &mw) == kNvmlSuccess) devs_[i].limit = mw / 1000.0;
    }
  }

  void sample(const Context& ctx, int64_t t) override {
    Nvml& nv = Nvml::get();
    if (!nv.ok || ctx.final) return;
    std::set<unsigned> pids;
    if (comparable_pids_)
      for (const Proc& p : ctx.tree) pids.insert(static_cast<unsigned>(p.pid));
    double proc_bytes = 0;
    for (std::size_t i = 0; i < nv.devs.size(); ++i) {
      auto* d = nv.devs[i];
      Dev& s = devs_[i];
      const NodeRef node = device_node(static_cast<unsigned>(i));
      NvmlMemory m{};
      if (int rc = nv.memory(d, &m); rc == kNvmlSuccess) {
        s.used.add(static_cast<double>(m.used));
        series_.push_back({node, "gpu.memory.used", t, static_cast<double>(m.used)});
      } else s.used.err = rc;
      NvmlUtil u{};
      if (int rc = nv.util ? nv.util(d, &u) : kNvmlNotSupported; rc == kNvmlSuccess) {
        s.util.add(u.gpu);
        s.mem_util.add(u.memory);
        series_.push_back({node, "gpu.util", t, static_cast<double>(u.gpu)});
      } else s.util.err = s.mem_util.err = rc;
      unsigned v = 0;
      if (int rc = nv.power ? nv.power(d, &v) : kNvmlNotSupported; rc == kNvmlSuccess) s.power.add(v / 1000.0);
      else s.power.err = rc;
      if (int rc = nv.temperature ? nv.temperature(d, 0, &v) : kNvmlNotSupported; rc == kNvmlSuccess) s.temp.add(v);
      else s.temp.err = rc;
      if (int rc = nv.clock ? nv.clock(d, 1 /*SM*/, &v) : kNvmlNotSupported; rc == kNvmlSuccess) s.clock.add(v);
      else s.clock.err = rc;
      unsigned long long reasons = 0;
      if (int rc = nv.throttle ? nv.throttle(d, &reasons) : kNvmlNotSupported; rc == kNvmlSuccess)
        s.throttle.add((reasons & ~kNotThrottled) ? 1.0 : 0.0);
      else s.throttle.err = rc;
      if (!nv.procs) {
        proc_err_ = s.others.err = kNvmlNotSupported;
        continue;
      }
      NvmlProc buf[128];
      unsigned n = 128;
      if (int rc = nv.procs(d, &n, buf); rc == kNvmlSuccess) {
        proc_listed_ = true;
        // Others count only while the target has a context on this device too: a job on another GPU is not sharing.
        bool target_here = false;
        for (unsigned k = 0; k < n; ++k) target_here = target_here || pids.count(buf[k].pid) > 0;
        int others = 0;
        for (unsigned k = 0; k < n; ++k) {
          if (!pids.count(buf[k].pid)) {
#ifndef _WIN32  // under WDDM every desktop program has a compute context
            if (target_here && buf[k].pid != self_) {
              ++others;
              if (!s.other_names.count(buf[k].pid)) {
                std::string comm = read_file("/proc/" + std::to_string(buf[k].pid) + "/comm").value_or("");
                if (!comm.empty() && comm.back() == '\n') comm.pop_back();
                s.other_names[buf[k].pid] = comm;
              }
            }
#endif
            continue;
          }
          if (buf[k].used == ULLONG_MAX) {
            proc_err_ = kNvmlNotSupported;  // NVML_VALUE_NOT_AVAILABLE (e.g. WDDM)
            continue;
          }
          proc_matched_ = true;
          proc_bytes += static_cast<double>(buf[k].used);
        }
        s.others.add(others);
        s.target_seen = s.target_seen || target_here;
      } else proc_err_ = s.others.err = rc;
    }
    if (proc_matched_) proc_max_ = std::max(proc_max_, proc_bytes);
  }

  // A CUDA context took 143 MiB on WSL; other programs moved the device by at most 61 MiB over 16 CPU-only runs.
  static constexpr double kContextBytes = 100.0 * 1024 * 1024;

  void finish(const Context&, Output& out) override {
#ifndef _WIN32  // on Windows JobObserver records them
    for (auto m : kWddm) out.missing(std::string(m), Status::Unsupported, "WDDM counters exist on Windows only");
#endif
    Nvml& nv = Nvml::get();
    if (!nv.ok) {
      for (auto m : kNvml) out.missing(std::string(m), Status::Unsupported, nv.error);
      return;
    }
    for (std::size_t i = 0; i < devs_.size(); ++i) {
      const Dev& s = devs_[i];
      const NodeRef node = device_node(static_cast<unsigned>(i));
      char buf[96] = {}, id[96] = {};
      if (nv.name) nv.name(nv.devs[i], buf, sizeof buf);
      if (nv.uuid) nv.uuid(nv.devs[i], id, sizeof id);
      out.node(node, std::string("gpu") + std::to_string(i) + " " + buf,
               nlohmann::json{{"index", i}, {"name", buf}, {"uuid", id}}.dump());
      auto emit = [&](const char* metric, const Acc& a, bool mean, double scale = 1.0) {
        if (a.n > 0) out.put(metric, (mean ? a.sum / static_cast<double>(a.n) : a.max) * scale, node, a.n);
        else out.missing(metric, status_of(a.err), a.err ? nv.err(a.err) : "no sample: target ended within the first interval", node);
      };
      emit("gpu.memory.used.sampled_max", s.used, false);
      if (s.base) out.put("gpu.memory.used.baseline", *s.base, node);
      else out.missing("gpu.memory.used.baseline", Status::Unknown, "baseline read failed", node);
      if (s.base && s.used.n > 0) out.put("gpu.memory.used.delta_max", std::max(0.0, s.used.max - *s.base), node, s.used.n);
      else out.missing("gpu.memory.used.delta_max", Status::Unknown, "needs baseline and samples", node);
      if (s.total) out.put("gpu.memory.total", *s.total, node);
      else out.missing("gpu.memory.total", Status::Unknown, "memory info read failed", node);
      emit("gpu.util.sampled_mean", s.util, true);
      emit("gpu.util.sampled_max", s.util, false);
      emit("gpu.mem_util.sampled_mean", s.mem_util, true);
      emit("gpu.power.sampled_mean", s.power, true);
      if (s.limit) out.put("gpu.power.limit", *s.limit, node);
      else out.missing("gpu.power.limit", Status::Unsupported, "power limit not reported", node);
      emit("gpu.temp.sampled_max", s.temp, false);
      emit("gpu.clock.sm.sampled_mean", s.clock, true);
      emit("gpu.throttle.ratio", s.throttle, true);
#ifdef _WIN32
      out.missing("gpu.others.sampled_max", Status::Unsupported, "under WDDM, NVML lists every desktop program", node);
#else
      if (!comparable_pids_)
        out.missing("gpu.others.sampled_max", Status::Unknown,
                    "NVML's process ids belong to another PID namespace (a container: --pid=host)", node);
      else if (wsl_ && s.others.n > 0 && s.others.max == 0 &&
               (s.target_seen || (s.base && s.used.n > 0 && s.used.max - *s.base >= kContextBytes)))
        // Polled every 100 ms beside a running program, WSL's list left out now the program, now the other one, now
        // neither (2026-12-08): what it shows is there, what it omits may be there too.
        out.missing("gpu.others.sampled_max", Status::Unknown,
                    "none seen, but under WSL NVML leaves GPU programs out of its process list at times", node);
      else emit("gpu.others.sampled_max", s.others, false);
      for (const auto& [pid, comm] : s.other_names) {
        const std::string p = std::to_string(pid);
        out.node({"other_process", "pid:" + p}, (comm.empty() ? std::string("?") : comm) + " (pid " + p + ")",
                 nlohmann::json{{"pid", pid}, {"device", i}}.dump());
      }
#endif
    }
    for (const auto& e : series_) out.sample(e.name, e.t, e.v, e.node);
    if (proc_matched_) out.put("gpu.memory.process.sampled_max", proc_max_);
#ifdef _WIN32
    else out.missing("gpu.memory.process.sampled_max", Status::Unsupported, "NVML has none under WDDM; see gpu.process.memory.*");
#else
    else if (!comparable_pids_)
      out.missing("gpu.memory.process.sampled_max", Status::Unknown,
                  "NVML's process ids belong to the initial PID namespace, and wz runs in another (a container: --pid=host)");
    else if (proc_err_) out.missing("gpu.memory.process.sampled_max", status_of(proc_err_), "per-process GPU memory: " + nv.err(proc_err_));
    else
      out.missing("gpu.memory.process.sampled_max", Status::Unknown,
                  !proc_listed_ ? "no sample: target ended within the first interval"
                  : wsl_        ? "the target was not in NVML's process list: no GPU use, or WSL leaving it out (it does at times)"
                                : "no target process in NVML process list (no GPU use)");
#endif
  }

 private:
  static Status status_of(int rc) {
    return rc == kNvmlNotSupported ? Status::Unsupported : rc == kNvmlNoPermission ? Status::Denied : rc ? Status::Error : Status::Unknown;
  }
  struct Dev {
    Acc used, util, mem_util, power, temp, clock, throttle, others;
    std::optional<double> base, total, limit;
    std::map<unsigned, std::string> other_names;  // pid -> comm, read when first seen
    bool target_seen = false;  // in the process list at some sample
  };
  struct Point {
    NodeRef node;
    std::string name;
    int64_t t;
    double v;
  };
  std::vector<Dev> devs_;
  std::vector<Point> series_;
  double proc_max_ = 0;
  bool proc_matched_ = false, proc_listed_ = false, comparable_pids_ = true, wsl_ = false;
  int proc_err_ = 0;
  unsigned self_ = 0;
};

}  // namespace

CollectorPtr make_gpu_collector() { return std::make_unique<GpuCollector>(); }

}  // namespace wz
