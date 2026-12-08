#pragma once
// Compile-time metric registry. Changing a definition requires bumping its version;
// the DB keeps every (id, version) snapshot and refuses silent redefinition.

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string_view>

namespace wz {

enum class Type : uint8_t { Counter, Gauge, Ratio, Info };
enum class Agg : uint8_t { Sum, Max, Min, Mean, Last };
enum class Direction : uint8_t { Lower, Higher, None };
enum class Fidelity : uint8_t { Exact, Counted, Sampled, Derived };

struct MetricDef {
  std::string_view id, parent, unit, source, scope;
  Type type;
  Agg agg;
  Direction dir;
  Fidelity fidelity;

  uint32_t version = 1;
  std::string_view capacity_ref = {};
  std::string_view limitations = {};
};

inline constexpr std::string_view kGroups[] = {"time", "cpu",     "memory", "gpu", "cuda",
                                               "io",   "network", "energy", "os",  "instruction"};
inline constexpr std::string_view kUnits[] = {"s",     "bytes", "count", "cores",   "percent",
                                              "ratio", "MHz",   "W",     "J",       "celsius"};
inline constexpr std::string_view kScopes[] = {"run", "device", "system", "function", "kernel",
                                               "memcpy", "alloc_bucket"};

using enum Type;
using enum Agg;
using enum Direction;
using enum Fidelity;

// clang-format off
inline constexpr MetricDef kMetrics[] = {
  // ---- time ----
  {"time.wall", "time", "s", "clock", "run", Counter, Sum, Lower, Exact, 2, {},
   "monotonic time from target launch or resume to observed exit"},
  // v3: Windows covers the whole job, not only the target.
  {"time.cpu", "time", "s", "native process accounting", "run", Counter, Sum, Lower, Exact, 3, {},
   "user+system; Linux/macOS include descendants reaped by the target; Windows includes all descendants (one process: thread cycle counts, several: 15.6 ms ticks)"},
  {"time.cpu.user", "time.cpu", "s", "native process accounting", "run", Counter, Sum, Lower, Exact, 3, {},
   "same process scope as time.cpu; Windows advances in 15.6 ms ticks"},
  {"time.cpu.system", "time.cpu", "s", "native process accounting", "run", Counter, Sum, Lower, Exact, 3, {},
   "same process scope as time.cpu; Windows advances in 15.6 ms ticks"},

  // ---- cpu ----
  {"cpu.cores.mean", "cpu", "cores", "derived", "run", Ratio, Mean, None, Derived, 1, "os.cpu.logical",
   "time.cpu / time.wall"},
  {"cpu.cores.sampled_max", "cpu.cores.mean", "cores", "procfs", "run", Gauge, Max, None, Sampled, 2,
   "os.cpu.logical", "per-interval deltas over live processes (Windows: the job, in 15.6 ms ticks); bursts shorter than the interval are averaged"},

  // ---- memory ----
  {"memory.rss.peak", "memory", "bytes", "native process accounting", "run", Gauge, Max, Lower, Exact, 3, "memory.system.total",
   "largest single process; Windows: peak working set of the target, and of descendants alive at a sample"},
  {"memory.rss.sampled_max", "memory.rss.peak", "bytes", "procfs", "run", Gauge, Max, Lower, Sampled, 2,
   "memory.system.total", "sum over live processes (Windows: working sets); peaks shorter than the interval may be missed"},
  {"memory.rss.sampled_mean", "memory.rss.peak", "bytes", "procfs", "run", Gauge, Mean, Lower, Sampled},
  {"memory.swap.sampled_max", "memory.rss.peak", "bytes", "procfs", "run", Gauge, Max, Lower, Sampled},
  {"memory.page_faults", "memory", "count", "rusage", "run", Counter, Sum, Lower, Exact, 2, {},
   "Windows: soft and hard faults of the whole job"},
  {"memory.page_faults.major", "memory.page_faults", "count", "rusage", "run", Counter, Sum, Lower, Exact},
  {"memory.page_faults.minor", "memory.page_faults", "count", "rusage", "run", Counter, Sum, Lower, Exact},
  {"memory.system.total", "memory", "bytes", "procfs", "system", Info, Last, None, Exact},
  {"memory.system.available.min", "memory.system.total", "bytes", "procfs", "system", Gauge, Min, Higher,
   Sampled, 1, {}, "system-wide; includes other processes"},
  {"memory.alloc.count", "memory", "count", "probe:alloc", "run", Counter, Sum, Lower, Counted, 1, {},
   "deep 'alloc': LD_PRELOAD malloc interposition; dynamically linked glibc programs only"},
  {"memory.alloc.bytes", "memory.alloc.count", "bytes", "probe:alloc", "run", Counter, Sum, Lower, Counted, 1,
   {}, "usable size reported by the allocator"},
  {"memory.alloc.frees", "memory.alloc.count", "count", "probe:alloc", "run", Counter, Sum, None, Counted},
  {"memory.alloc.live_peak", "memory.alloc.count", "bytes", "probe:alloc", "run", Gauge, Max, Lower, Counted, 1,
   {}, "sum of per-process peaks (upper bound for multi-process targets)"},
  {"memory.alloc.leaked", "memory.alloc.count", "bytes", "probe:alloc", "run", Gauge, Last, Lower, Counted, 1,
   {}, "live at exit; processes killed by signals report nothing"},
  {"memory.alloc.bucket.count", "memory.alloc.count", "count", "probe:alloc", "alloc_bucket", Counter, Sum,
   Lower, Counted, 1, {}, "allocations per power-of-two size bucket"},

  // ---- gpu (NVML) ----
  {"gpu.memory.used.sampled_max", "gpu", "bytes", "nvml", "device", Gauge, Max, Lower, Sampled, 1,
   "gpu.memory.total", "device-wide; includes other processes"},
  {"gpu.memory.used.baseline", "gpu.memory.used.sampled_max", "bytes", "nvml", "device", Gauge, Last, None,
   Sampled, 1, {}, "device memory in use just before the target started"},
  {"gpu.memory.used.delta_max", "gpu.memory.used.sampled_max", "bytes", "derived", "device", Gauge, Max, Lower,
   Derived, 1, "gpu.memory.total", "sampled_max - baseline; other processes can contribute"},
  {"gpu.memory.process.sampled_max", "gpu.memory.used.sampled_max", "bytes", "nvml", "run", Gauge, Max, Lower,
   Sampled, 1, "gpu.memory.total", "per-process accounting; often unsupported under WSL/vGPU"},
  // Three accounts of GPU memory that must not be mixed: NVML device use, NVML per process, WDDM per process.
  {"gpu.process.memory.dedicated.sampled_max", "gpu", "bytes", "wddm", "run", Gauge, Max, Lower, Sampled, 1, {},
   "Windows, any vendor: dedicated memory of the target's processes; 0 = no GPU memory seen at a sample"},
  {"gpu.process.memory.shared.sampled_max", "gpu.process.memory.dedicated.sampled_max", "bytes", "wddm", "run", Gauge,
   Max, Lower, Sampled, 1, {}, "Windows, any vendor: system memory the GPU uses for the target's processes"},
  {"gpu.process.engine.time", "gpu", "s", "wddm", "run", Counter, Sum, Lower, Sampled, 1, {},
   "Windows, any vendor: running time over all engines (3D, compute, copy, video) up to the last sample; engines overlap"},
  {"gpu.memory.total", "gpu", "bytes", "nvml", "device", Info, Last, None, Exact},
  {"gpu.util.sampled_mean", "gpu", "percent", "nvml", "device", Gauge, Mean, None, Sampled, 1, {},
   "NVML busy fraction over its own 1/6-1 s window; device-wide"},
  {"gpu.util.sampled_max", "gpu.util.sampled_mean", "percent", "nvml", "device", Gauge, Max, None, Sampled},
  {"gpu.mem_util.sampled_mean", "gpu.util.sampled_mean", "percent", "nvml", "device", Gauge, Mean, None, Sampled,
   1, {}, "memory controller busy fraction"},
  {"gpu.power.sampled_mean", "gpu", "W", "nvml", "device", Gauge, Mean, Lower, Sampled, 1, "gpu.power.limit"},
  {"gpu.power.limit", "gpu.power.sampled_mean", "W", "nvml", "device", Info, Last, None, Exact},
  {"gpu.temp.sampled_max", "gpu.power.sampled_mean", "celsius", "nvml", "device", Gauge, Max, Lower, Sampled},
  {"gpu.clock.sm.sampled_mean", "gpu.power.sampled_mean", "MHz", "nvml", "device", Gauge, Mean, None, Sampled},
  {"gpu.throttle.ratio", "gpu.power.sampled_mean", "ratio", "nvml", "device", Gauge, Mean, Lower, Sampled, 1, {},
   "fraction of samples with power/thermal/hw slowdown active (idle excluded)"},
  {"gpu.others.sampled_max", "gpu.util.sampled_mean", "count", "nvml", "device", Gauge, Max, None, Sampled, 1, {},
   "Linux and WSL: most processes outside the target with a CUDA context on the device at one sample in which the "
   "target had one there too; nodes "
   "'other_process' name them. Programs of the Windows host are not seen from WSL"},

  // ---- cuda (deep, CUPTI) ----
  {"cuda.kernel.time", "cuda", "s", "cupti", "run", Counter, Sum, Lower, Counted, 1, {},
   "deep 'cuda': sum of kernel durations; concurrent kernels overlap"},
  {"cuda.kernel.count", "cuda.kernel.time", "count", "cupti", "run", Counter, Sum, None, Counted},
  {"cuda.memcpy.time", "cuda", "s", "cupti", "run", Counter, Sum, Lower, Counted},
  {"cuda.memcpy.bytes", "cuda.memcpy.time", "bytes", "cupti", "run", Counter, Sum, Lower, Counted},
  {"cuda.memcpy.count", "cuda.memcpy.time", "count", "cupti", "run", Counter, Sum, None, Counted},
  {"cuda.gpu.active.ratio", "cuda", "ratio", "derived", "run", Ratio, Mean, Higher, Derived, 1, {},
   "union of kernel+memcpy intervals / time.wall"},

  // ---- io (procfs) ----
  {"io.read.bytes", "io", "bytes", "procfs", "run", Counter, Sum, Lower, Counted, 1, {},
   "storage layer; page-cache hits excluded; descendants count once reaped"},
  {"io.read.chars", "io.read.bytes", "bytes", "procfs", "run", Counter, Sum, Lower, Counted, 2, {},
   "bytes passed to read-like syscalls, including cache hits; Windows: file, device and pipe reads of the job"},
  {"io.read.syscalls", "io.read.bytes", "count", "procfs", "run", Counter, Sum, Lower, Counted, 2, {},
   "Windows: read operations of the job"},
  {"io.write.bytes", "io", "bytes", "procfs", "run", Counter, Sum, Lower, Counted, 1, {},
   "bytes sent to the storage layer (dirty page writeback attributed to the writer)"},
  {"io.write.chars", "io.write.bytes", "bytes", "procfs", "run", Counter, Sum, Lower, Counted, 2, {},
   "Windows: file, device and pipe writes of the job"},
  {"io.write.syscalls", "io.write.bytes", "count", "procfs", "run", Counter, Sum, Lower, Counted, 2, {},
   "Windows: write operations of the job"},

  // ---- network (system-wide) ----
  {"network.rx.bytes", "network", "bytes", "procfs", "system", Counter, Sum, None, Counted, 1, {},
   "system-wide over non-loopback interfaces; not attributed to the target"},
  {"network.tx.bytes", "network", "bytes", "procfs", "system", Counter, Sum, None, Counted, 1, {},
   "system-wide over non-loopback interfaces; not attributed to the target"},

  // ---- energy ----
  {"energy.cpu.package", "energy", "J", "powercap", "system", Counter, Sum, Lower, Counted, 2, {},
   "RAPL package domain of the whole system, never the target alone; Linux powercap (usually root-only), Windows Energy Meter"},
  {"energy.gpu", "energy", "J", "nvml", "device", Counter, Sum, Lower, Counted, 1, {}, "device-wide"},

  // ---- os ----
  {"os.cpu.logical", "os", "cores", "sysconf", "system", Info, Last, None, Exact},
  {"os.processes.observed", "os", "count", "procfs", "run", Gauge, Max, None, Sampled, 1, {},
   "distinct processes seen; ones living shorter than the interval may be missed"},
  {"os.threads.sampled_max", "os", "count", "procfs", "run", Gauge, Max, None, Sampled},
  {"os.context_switches.voluntary", "os", "count", "rusage", "run", Counter, Sum, Lower, Exact},
  {"os.context_switches.involuntary", "os", "count", "rusage", "run", Counter, Sum, Lower, Exact},

  // ---- instruction (PMU, sampling) ----
  {"instruction.count", "instruction", "count", "perf", "run", Counter, Sum, Lower, Counted, 1, {},
   "user space only; scaled when counters are multiplexed"},
  {"instruction.cycles", "instruction", "count", "perf", "run", Counter, Sum, Lower, Counted, 1, {},
   "user space only; scaled when counters are multiplexed"},
  // v2: ratios say how, not how much. Fewer instructions can lower the IPC of a faster program, so no direction.
  {"instruction.ipc", "instruction", "ratio", "derived", "run", Ratio, Mean, None, Derived, 2, {},
   "no direction: cost is in instruction.cycles and time"},
  {"instruction.branch.misses", "instruction.ipc", "count", "perf", "run", Counter, Sum, Lower, Counted},
  {"instruction.branch.miss_ratio", "instruction.ipc", "ratio", "derived", "run", Ratio, Mean, None, Derived, 2, {},
   "no direction: cost is in instruction.branch.misses"},
  {"instruction.cache.misses", "instruction.ipc", "count", "perf", "run", Counter, Sum, Lower, Counted, 1, {},
   "last-level cache, as defined by the PMU"},
  {"instruction.cache.miss_ratio", "instruction.ipc", "ratio", "derived", "run", Ratio, Mean, None, Derived, 2, {},
   "no direction: cost is in instruction.cache.misses"},
  // v2: profiling is on by default (measured overhead within noise); no longer a deep collector.
  {"instruction.profile.samples", "instruction", "count", "perf", "run", Counter, Sum, None, Sampled, 3, {},
   "1 sample per ms of CPU per thread (Windows: per 10 ms), user space only; Windows stops the thread to read its instruction pointer, and kernel time shows at the system call"},
  // v2: samples without a symbol are attributed to their mapped file as "[file] (no symbol)" nodes.
  {"instruction.profile.self_ratio", "instruction.profile.samples", "ratio", "perf", "function", Gauge, Last,
   Lower, Sampled, 2, {}, "share of samples whose IP is inside the function (self time, no callers)"},
  // v2: describes the observation, not the program: no direction, so it never decides a verdict.
  {"instruction.profile.unresolved_ratio", "instruction.profile.samples", "ratio", "perf", "run", Gauge, Last,
   None, Sampled, 2, {}, "samples without a symbol (stripped/JIT/short-lived process)"},
};
// clang-format on

inline constexpr std::size_t kMetricCount = std::size(kMetrics);

constexpr std::string_view group_of(std::string_view id) { return id.substr(0, id.find('.')); }

constexpr const MetricDef* find_metric(std::string_view id) {
  for (const auto& m : kMetrics)
    if (m.id == id) return &m;
  return nullptr;
}

namespace detail {
template <class List>
constexpr bool contains(const List& list, std::string_view s) {
  for (auto x : list)
    if (x == s) return true;
  return false;
}

consteval bool registry_valid() {
  for (std::size_t i = 0; i < kMetricCount; ++i) {
    const MetricDef& m = kMetrics[i];
    if (m.id.empty() || m.version == 0) return false;
    if (!contains(kGroups, group_of(m.id)) || !contains(kUnits, m.unit) || !contains(kScopes, m.scope))
      return false;
    bool parent_ok = m.parent == group_of(m.id);
    for (std::size_t j = 0; j < i; ++j) {
      if (kMetrics[j].id == m.id) return false;                       // unique ids
      if (kMetrics[j].id == m.parent && group_of(m.parent) == group_of(m.id)) parent_ok = true;  // parent first
    }
    if (!parent_ok) return false;
    if (!m.capacity_ref.empty()) {  // index-based: GCC+UBSan rejects pointer compares in consteval
      bool cap_ok = false;
      for (std::size_t j = 0; j < kMetricCount; ++j)
        if (kMetrics[j].id == m.capacity_ref && kMetrics[j].unit == m.unit) cap_ok = true;
      if (!cap_ok) return false;
    }
  }
  return true;
}
}  // namespace detail

static_assert(detail::registry_valid(), "metric registry: invalid id/unit/scope/parent/capacity_ref");

constexpr std::string_view to_string(Type t) {
  constexpr std::string_view s[] = {"counter", "gauge", "ratio", "info"};
  return s[static_cast<int>(t)];
}
constexpr std::string_view to_string(Agg a) {
  constexpr std::string_view s[] = {"sum", "max", "min", "mean", "last"};
  return s[static_cast<int>(a)];
}
constexpr std::string_view to_string(Direction d) {
  constexpr std::string_view s[] = {"lower", "higher", "none"};
  return s[static_cast<int>(d)];
}
constexpr std::string_view to_string(Fidelity f) {
  constexpr std::string_view s[] = {"exact", "counted", "sampled", "derived"};
  return s[static_cast<int>(f)];
}

}  // namespace wz
