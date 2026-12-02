// Windows job observation: process accounting of the whole job, sampled memory and cores, process tree,
// system-wide network, and the NVML collectors shared with Linux.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>  // before windows.h
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>

#include "observe_windows.hpp"

#include <psapi.h>
#include <tlhelp32.h>

#if defined(_M_X64) || defined(__x86_64__)
#include <intrin.h>
#endif

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "clock.hpp"
#include "collectors/collector.hpp"
#include "perf_windows.hpp"

namespace wz {

std::string utf8(std::wstring_view text) {
  if (text.empty()) return {};
  const int n = static_cast<int>(text.size());
  const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), n, nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<std::size_t>(size), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), n, out.data(), size, nullptr, nullptr);
  return out;
}

namespace {

std::vector<DWORD> job_processes(HANDLE job) {
  for (std::size_t capacity = 64; capacity <= 65536; capacity *= 4) {
    std::vector<ULONG_PTR> buffer(2 + capacity);  // header (two DWORDs) plus one slot per process
    auto* list = reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST*>(buffer.data());
    const auto bytes = static_cast<DWORD>(buffer.size() * sizeof(ULONG_PTR));
    if (QueryInformationJobObject(job, JobObjectBasicProcessIdList, list, bytes, nullptr)) {
      std::vector<DWORD> out;
      for (DWORD i = 0; i < list->NumberOfProcessIdsInList; ++i)
        out.push_back(static_cast<DWORD>(list->ProcessIdList[i]));
      return out;
    }
    if (GetLastError() != ERROR_MORE_DATA) break;
  }
  return {};
}

uint64_t created_at(HANDLE process) {
  FILETIME created{}, exited{}, system{}, user{};
  if (!process || !GetProcessTimes(process, &created, &exited, &system, &user)) return 0;
  return uint64_t{created.dwHighDateTime} << 32 | created.dwLowDateTime;
}

}  // namespace

RunProcesses::RunProcesses(HANDLE job, DWORD root) : job_(job) { add(root, 0, false); }

bool RunProcesses::add(DWORD pid, DWORD parent, bool check_parent) {
  constexpr DWORD kAccess = SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION;
  UniqueHandle h{OpenProcess(kAccess | PROCESS_VM_READ, FALSE, pid)};
  if (!h) h.reset(OpenProcess(kAccess, FALSE, pid));
  if (!h) return false;
  BOOL in_job = FALSE;
  if (!IsProcessInJob(h.get(), job_, &in_job)) return false;
  // An older process with the same parent id is a child of an earlier process that had this id.
  if (check_parent && created_at(h.get()) < created_at(seen_[parent].handle.get())) return false;
  const std::lock_guard lock(mutex_);
  seen_[pid] = {std::move(h), parent, {}, !in_job};
  return true;
}

std::vector<RunProcesses::Entry> RunProcesses::scan() {
  for (const DWORD pid : job_processes(job_))
    if (!seen_.count(pid)) add(pid, 0, false);
  std::vector<Entry> all, ours;
  UniqueHandle snap{CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)};
  if (snap.get() == INVALID_HANDLE_VALUE) return ours;
  PROCESSENTRY32W e{};
  e.dwSize = sizeof e;
  for (BOOL more = Process32FirstW(snap.get(), &e); more; more = Process32NextW(snap.get(), &e))
    all.push_back({e.th32ProcessID, e.th32ParentProcessID, e.cntThreads, utf8(e.szExeFile)});
  std::set<DWORD> refused;
  for (bool grew = true; grew;) {
    grew = false;
    for (const Entry& p : all)
      if (seen_.count(p.parent) && !seen_.count(p.pid) && p.pid && p.pid != p.parent && !refused.count(p.pid)) {
        if (add(p.pid, p.parent, true)) grew = true;
        else refused.insert(p.pid);
      }
  }
  const std::lock_guard lock(mutex_);
  for (Entry& p : all) {
    const auto it = seen_.find(p.pid);
    if (it == seen_.end()) continue;
    it->second.parent = p.parent;
    it->second.name = p.name;
    ours.push_back(std::move(p));
  }
  return ours;
}

std::vector<DWORD> RunProcesses::running() const {
  auto out = job_processes(job_);
  const std::lock_guard lock(mutex_);
  for (const auto& [pid, p] : seen_)
    if (p.outside && WaitForSingleObject(p.handle.get(), 0) == WAIT_TIMEOUT) out.push_back(pid);
  return out;
}

void RunProcesses::terminate_outside() const {
  const std::lock_guard lock(mutex_);
  for (const auto& [pid, p] : seen_) {
    if (!p.outside || WaitForSingleObject(p.handle.get(), 0) != WAIT_TIMEOUT) continue;
    if (UniqueHandle h{OpenProcess(PROCESS_TERMINATE, FALSE, pid)}) TerminateProcess(h.get(), 124);
  }
}

int64_t read_tsc() {
#if defined(_M_X64) || defined(__x86_64__)
  return static_cast<int64_t>(__rdtsc());
#else
  return 0;
#endif
}

std::optional<double> tsc_hz(int64_t tsc0, int64_t ns0) {
#if defined(_M_X64) || defined(__x86_64__)
  while (mono_ns() - ns0 < 2'000'000) {}  // at least 2 ms of baseline
  const int64_t ns1 = mono_ns(), tsc1 = read_tsc();
  return static_cast<double>(tsc1 - tsc0) * 1e9 / static_cast<double>(ns1 - ns0);
#else
  (void)tsc0;
  (void)ns0;
  return std::nullopt;
#endif
}

namespace {

double seconds100ns(LONGLONG ticks) { return static_cast<double>(ticks) / 1e7; }

std::optional<std::pair<double, double>> network_bytes() {  // rx, tx over non-loopback interfaces
  MIB_IF_TABLE2* table = nullptr;
  if (GetIfTable2(&table) != NO_ERROR || !table) return std::nullopt;
  double rx = 0, tx = 0;
  for (ULONG i = 0; i < table->NumEntries; ++i) {
    const MIB_IF_ROW2& row = table->Table[i];
    // Filter drivers repeat the traffic of the interface below them.
    if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK || row.InterfaceAndOperStatusFlags.FilterInterface) continue;
    rx += static_cast<double>(row.InOctets);
    tx += static_cast<double>(row.OutOctets);
  }
  FreeMibTable(table);
  return std::pair{rx, tx};
}

struct Stat {
  double sum = 0, max = 0;
  int64_t n = 0;
  void add(double v) {
    sum += v;
    max = std::max(max, v);
    ++n;
  }
};

constexpr const char* kNoSample = "no sample: target ended within the first interval";

// "pid_1234_luid_..." of GPU counter instances
DWORD instance_pid(const std::wstring& name) {
  return name.compare(0, 4, L"pid_") == 0 ? static_cast<DWORD>(wcstoul(name.c_str() + 4, nullptr, 10)) : 0;
}

// GPU memory and engine time of the job's processes, as WDDM accounts them.
struct GpuProcess {
  PerfCounter dedicated{kGpuProcessMemory, kGpuDedicatedUsage}, shared{kGpuProcessMemory, kGpuSharedUsage},
      running{kGpuEngine, kGpuRunningTime};
  double dedicated_max = 0, shared_max = 0;
  std::map<std::wstring, long long> engine;  // last seen value per process and engine: they vanish with the process
  int64_t memory_samples = 0, engine_samples = 0;

  void sample(const std::set<DWORD>& pids) {
    auto total = [&](PerfCounter& c) -> std::optional<double> {
      const auto values = c.read();
      if (!values) return std::nullopt;
      double sum = 0;
      for (const auto& [name, v] : *values)
        if (pids.count(instance_pid(name))) sum += static_cast<double>(v);
      return sum;
    };
    const auto d = total(dedicated), s = total(shared);
    if (d && s) {
      dedicated_max = std::max(dedicated_max, *d);
      shared_max = std::max(shared_max, *s);
      ++memory_samples;
    }
    if (const auto values = running.read()) {
      for (const auto& [name, v] : *values)
        if (v > 0 && pids.count(instance_pid(name))) engine[name] = std::max(engine[name], v);
      ++engine_samples;
    }
  }

  void finish(Output& out, bool sampled) {
    constexpr const char* kNoSet = "this system has no WDDM GPU counters";
    auto none = [&](const char* id) {
      out.missing(id, sampled ? Status::Unsupported : Status::Unknown, sampled ? kNoSet : kNoSample);
    };
    if (memory_samples > 0) {
      out.put("gpu.process.memory.dedicated.sampled_max", dedicated_max, {}, memory_samples);
      out.put("gpu.process.memory.shared.sampled_max", shared_max, {}, memory_samples);
    } else {
      none("gpu.process.memory.dedicated.sampled_max");
      none("gpu.process.memory.shared.sampled_max");
    }
    if (engine_samples > 0) {
      double ticks = 0;
      for (const auto& [name, v] : engine) ticks += static_cast<double>(v);
      out.put("gpu.process.engine.time", ticks / 1e7, {}, engine_samples);
    } else {
      none("gpu.process.engine.time");
    }
  }
};

}  // namespace

struct JobObserver::Impl {
  HANDLE job;
  DWORD root;
  NativeObserve what;
  Context ctx;
  CollectorPtr gpu, energy;
  std::unique_ptr<GpuProcess> gpu_process;
  int64_t samples = 0;
  RunProcesses* run = nullptr;
  std::map<DWORD, std::pair<DWORD, std::string>> procs;  // pid -> parent pid, image name
  std::map<DWORD, int64_t> first_seen;
  Stat rss, cores, threads;
  double peak_single = 0;
  std::optional<double> available_min;
  std::vector<std::pair<int64_t, double>> rss_series, core_series;
  double last_cpu = 0;
  int64_t last_t = 0;
  std::optional<std::pair<double, double>> net0;
  int64_t tsc0 = read_tsc(), ns0 = mono_ns();

  bool on(std::string_view name) const { return !what.collector_on || what.collector_on(name); }

  std::optional<JOBOBJECT_BASIC_AND_IO_ACCOUNTING_INFORMATION> accounting() const {
    JOBOBJECT_BASIC_AND_IO_ACCOUNTING_INFORMATION info{};
    if (!QueryInformationJobObject(job, JobObjectBasicAndIoAccountingInformation, &info, sizeof info, nullptr))
      return std::nullopt;
    return info;
  }

  // What the processes outside the job add to its accounting. Read from their handles, so also after their exit.
  struct Outside {
    int64_t n = 0;
    double user = 0, system = 0, faults = 0, peak = 0;
    ULONG64 cycles = 0;
    bool all_cycles = true;
    IO_COUNTERS io{};
    std::set<std::string> names;
  };
  Outside outside() const {
    Outside o;
    for (const auto& [pid, p] : run->seen()) {
      if (!p.outside) continue;
      ++o.n;
      o.names.insert(p.name);
      FILETIME created{}, exited{}, kernel{}, user{};
      auto ticks = [](const FILETIME& f) { return seconds100ns(static_cast<LONGLONG>(uint64_t{f.dwHighDateTime} << 32 | f.dwLowDateTime)); };
      if (GetProcessTimes(p.handle.get(), &created, &exited, &kernel, &user)) {
        o.user += ticks(user);
        o.system += ticks(kernel);
      }
      ULONG64 c = 0;
      if (QueryProcessCycleTime(p.handle.get(), &c) && c > 0) o.cycles += c;
      else o.all_cycles = false;
      PROCESS_MEMORY_COUNTERS m{};
      if (GetProcessMemoryInfo(p.handle.get(), &m, sizeof m)) {
        o.faults += m.PageFaultCount;
        o.peak = std::max(o.peak, static_cast<double>(m.PeakWorkingSetSize));
      }
      IO_COUNTERS io{};
      if (GetProcessIoCounters(p.handle.get(), &io)) {
        o.io.ReadTransferCount += io.ReadTransferCount;
        o.io.ReadOperationCount += io.ReadOperationCount;
        o.io.WriteTransferCount += io.WriteTransferCount;
        o.io.WriteOperationCount += io.WriteOperationCount;
      }
    }
    return o;
  }
};

JobObserver::JobObserver(HANDLE job, DWORD root_pid, const NativeObserve& what, RunProcesses& processes)
    : impl_(std::make_unique<Impl>()) {
  Impl& s = *impl_;
  s.job = job;
  s.run = &processes;
  s.root = root_pid;
  s.what = what;
  s.ctx.root = static_cast<pid_t>(root_pid);
  s.ctx.interval_ns = what.interval_ns;
  s.ctx.max_nodes = what.max_nodes;
  if (s.on("gpu")) {
    s.gpu = make_gpu_collector();
    s.gpu_process = std::make_unique<GpuProcess>();
  }
  if (s.on("energy")) s.energy = make_energy_collector();
  if (s.gpu) s.gpu->start(s.ctx);
  if (s.energy) s.energy->start(s.ctx);
  if (s.on("network")) s.net0 = network_bytes();
}

JobObserver::~JobObserver() = default;

void JobObserver::sample(int64_t t) {
  Impl& s = *impl_;
  const auto found = s.run->scan();
  const auto list = s.run->running();
  const std::set<DWORD> pids(list.begin(), list.end());
  if (pids.empty()) return;
  ++s.samples;
  double rss = 0;
  for (const DWORD pid : pids) {
    const auto it = s.run->seen().find(pid);
    if (it == s.run->seen().end()) continue;
    PROCESS_MEMORY_COUNTERS m{};
    if (!GetProcessMemoryInfo(it->second.handle.get(), &m, sizeof m)) continue;
    rss += static_cast<double>(m.WorkingSetSize);
    s.peak_single = std::max(s.peak_single, static_cast<double>(m.PeakWorkingSetSize));
  }
  if (rss > 0) {
    s.rss.add(rss);
    s.rss_series.push_back({t, rss});
  }
  MEMORYSTATUSEX ms{};
  ms.dwLength = sizeof ms;
  if (GlobalMemoryStatusEx(&ms)) {
    const auto avail = static_cast<double>(ms.ullAvailPhys);
    s.available_min = std::min(s.available_min.value_or(avail), avail);
  }
  if (const auto acc = s.accounting(); acc && t > s.last_t) {
    const auto o = s.outside();
    const double cpu = seconds100ns(acc->BasicInfo.TotalUserTime.QuadPart + acc->BasicInfo.TotalKernelTime.QuadPart) + o.user + o.system;
    const double cores = (cpu - s.last_cpu) / (static_cast<double>(t - s.last_t) / 1e9);
    s.cores.add(cores);
    s.core_series.push_back({t, cores});
    s.last_cpu = cpu;
    s.last_t = t;
  }
  if (s.on("os")) {
    double n = 0;
    for (const auto& p : found) {
      if (!pids.count(p.pid)) continue;
      n += p.threads;
      s.procs[p.pid] = {p.parent, p.name};
      s.first_seen.try_emplace(p.pid, t);
    }
    if (n > 0) s.threads.add(n);
  }
  if (s.gpu) {
    s.ctx.tree.clear();
    for (const DWORD pid : pids) s.ctx.tree.push_back({static_cast<pid_t>(pid), 0});
    s.gpu->sample(s.ctx, t);
    s.gpu_process->sample(pids);
  }
}

void JobObserver::finish(NativeExit& r) {
  Impl& s = *impl_;
  Output& out = r.out;
  auto missing = [&](std::initializer_list<const char*> ids, Status st, const char* why) {
    for (const char* id : ids) out.missing(id, st, why);
  };
  const auto acc = s.accounting();
  const auto o = s.outside();
  if (o.n > 0) {
    std::string names;
    for (const auto& n : o.names) names += (names.empty() ? "" : ", ") + n;
    r.notes.push_back(names + " ran outside the job (a Microsoft Store program?): counted, but such processes that end between two samples are missed");
  }

  if (s.on("cpu")) {
    if (acc) {
      const double user = seconds100ns(acc->BasicInfo.TotalUserTime.QuadPart) + o.user;
      const double system = seconds100ns(acc->BasicInfo.TotalKernelTime.QuadPart) + o.system;
      std::optional<double> total = user + system;
      // One process: thread cycle counts are exact, while accounting advances in scheduler ticks (15.6 ms).
      ULONG64 cycles = 0;
      UniqueHandle root{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, s.root)};
      if (acc->BasicInfo.TotalProcesses == 1 && o.all_cycles && root && QueryProcessCycleTime(root.get(), &cycles) && cycles > 0) {
        if (const auto hz = tsc_hz(s.tsc0, s.ns0)) total = static_cast<double>(cycles + o.cycles) / *hz;
      }
      // Accounting charges whole 15.6 ms ticks to whatever runs when they end, so it is a sample with its own error.
      constexpr double kTick = 1.0 / 64;
      const double ticks = (user + system) / kTick, user_share = ticks > 0 ? user / (user + system) : 0;
      const double split_error = kTick * std::sqrt(1 + ticks * user_share * (1 - user_share));
      if (*total > 0) {
        out.put("time.cpu", *total);
        if (*total == user + system) out.metrics.back().error = kTick * std::sqrt(static_cast<double>(acc->BasicInfo.TotalProcesses + o.n));
        if (r.wall_ns > 0) out.put("cpu.cores.mean", *total / (static_cast<double>(r.wall_ns) / 1e9));
      } else {
        missing({"time.cpu", "cpu.cores.mean"}, Status::Unknown, "below one CPU accounting tick (15.6 ms)");
      }
      if (user + system > 0) {
        for (const auto& [id, value] : {std::pair{"time.cpu.user", user}, std::pair{"time.cpu.system", system}}) {
          out.put(id, value);
          out.metrics.back().error = split_error;
        }
      } else {
        missing({"time.cpu.user", "time.cpu.system"}, Status::Unknown, "below one CPU accounting tick (15.6 ms)");
      }
    }
    if (s.cores.n > 0) out.put("cpu.cores.sampled_max", s.cores.max, {}, s.cores.n);
    else missing({"cpu.cores.sampled_max"}, Status::Unknown, kNoSample);
    for (auto [t, v] : s.core_series) out.sample("cpu.cores", t, v);
  }

  if (s.on("memory")) {
    s.peak_single = std::max(s.peak_single, o.peak);
    if (s.peak_single > 0) r.peak_rss_bytes = std::max(r.peak_rss_bytes.value_or(0), s.peak_single);
    if (s.rss.n > 0) {
      out.put("memory.rss.sampled_max", s.rss.max, {}, s.rss.n);
      out.put("memory.rss.sampled_mean", s.rss.sum / static_cast<double>(s.rss.n), {}, s.rss.n);
      for (auto [t, v] : s.rss_series) out.sample("memory.rss", t, v);
    } else {
      missing({"memory.rss.sampled_max", "memory.rss.sampled_mean"}, Status::Unknown, kNoSample);
    }
    if (acc) out.put("memory.page_faults", static_cast<double>(acc->BasicInfo.TotalPageFaultCount) + o.faults);
    missing({"memory.page_faults.major", "memory.page_faults.minor"}, Status::Unsupported,
            "Windows counts soft and hard faults of a process together [via: wz on Linux, or WPR; needs: administrator for WPR]");
    missing({"memory.swap.sampled_max"}, Status::Unsupported, "Windows reports no per-process swap");
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof ms;
    if (GlobalMemoryStatusEx(&ms)) out.put("memory.system.total", static_cast<double>(ms.ullTotalPhys));
    if (s.available_min) out.put("memory.system.available.min", *s.available_min, {}, s.rss.n);
    else missing({"memory.system.available.min"}, Status::Unknown, kNoSample);
  }

  if (s.on("io")) {
    if (acc) {
      out.put("io.read.chars", static_cast<double>(acc->IoInfo.ReadTransferCount + o.io.ReadTransferCount));
      out.put("io.read.syscalls", static_cast<double>(acc->IoInfo.ReadOperationCount + o.io.ReadOperationCount));
      out.put("io.write.chars", static_cast<double>(acc->IoInfo.WriteTransferCount + o.io.WriteTransferCount));
      out.put("io.write.syscalls", static_cast<double>(acc->IoInfo.WriteOperationCount + o.io.WriteOperationCount));
    }
    missing({"io.read.bytes", "io.write.bytes"}, Status::Unsupported,
            "requested bytes are in io.*.chars [via: WPR disk I/O; needs: administrator]");
  }

  if (s.on("os")) {
    out.put("os.cpu.logical", static_cast<double>(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)));
    if (acc) out.put("os.processes.observed", static_cast<double>(acc->BasicInfo.TotalProcesses + o.n));
    if (s.threads.n > 0) out.put("os.threads.sampled_max", s.threads.max, {}, s.threads.n);
    else missing({"os.threads.sampled_max"}, Status::Unknown, kNoSample);
    missing({"os.context_switches.voluntary", "os.context_switches.involuntary"}, Status::Unsupported,
            "Windows keeps no such count per process [via: WPR CPU scheduling; needs: administrator]");
    auto ref = [&](DWORD pid) { return NodeRef{"process", std::to_string(pid) + ":0"}; };
    std::size_t emitted = 0;
    for (const auto& [pid, info] : s.procs) {
      if (emitted++ >= s.what.max_nodes) break;
      out.node(ref(pid), info.second + " (" + std::to_string(pid) + ")",
               json{{"pid", pid}, {"ppid", info.first}, {"first_seen_s", static_cast<double>(s.first_seen[pid]) / 1e9},
                    {"in_job", !s.run->seen().at(pid).outside}}.dump());
      if (pid == s.root) out.relations.push_back({ref(pid), run_node(), "part_of", "target process"});
      else if (s.procs.count(info.first))
        out.relations.push_back({ref(pid), ref(info.first), "child_of", "parent process id in a system snapshot"});
    }
  }

  if (s.on("network")) {
    const auto end = network_bytes();
    if (s.net0 && end) {
      out.put("network.rx.bytes", end->first - s.net0->first);
      out.put("network.tx.bytes", end->second - s.net0->second);
    } else {
      missing({"network.rx.bytes", "network.tx.bytes"}, Status::Error, "interface table unreadable");
    }
  }
  if (s.gpu) {
    s.gpu->finish(s.ctx, out);
    s.gpu_process->finish(out, s.samples > 0);
  }
  if (s.energy) s.energy->finish(s.ctx, out);
  if (s.on("instruction"))
    missing({"instruction.count", "instruction.cycles", "instruction.ipc", "instruction.branch.misses",
             "instruction.branch.miss_ratio", "instruction.cache.misses", "instruction.cache.miss_ratio"},
            Status::Unsupported, "no unprivileged access to hardware counters [via: wz on Linux, or WPR; needs: administrator for WPR]");
}

void describe_windows(json& env) {
  auto text = [](const wchar_t* key, const wchar_t* name) {
    wchar_t buf[256] = {};
    DWORD size = sizeof buf;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS) return std::string();
    return utf8(buf);
  };
  const std::string build = text(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber");
  env["os"] = build.empty() ? std::string("Windows") : "Windows build " + build;
  std::string cpu = text(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString");
  while (!cpu.empty() && cpu.back() == ' ') cpu.pop_back();
  if (!cpu.empty()) env["cpu"] = cpu;
  wchar_t host[MAX_COMPUTERNAME_LENGTH + 1] = {};
  DWORD n = MAX_COMPUTERNAME_LENGTH + 1;
  if (GetComputerNameW(host, &n)) env["host"] = utf8({host, n});
  env["cpus_online"] = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
  make_gpu_collector()->describe(env);
}

}  // namespace wz
