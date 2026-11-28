// OS: scheduler/process facts, the observed process tree (nodes + child_of relations),
// and the environment record that makes runs comparable.

#include <sched.h>
#include <sys/utsname.h>
#include <unistd.h>

#include <algorithm>
#include <map>

#include "collector.hpp"

namespace wz {
namespace {

constexpr std::string_view kOwn[] = {"os.cpu.logical", "os.processes.observed", "os.threads.sampled_max",
                                     "os.context_switches.voluntary", "os.context_switches.involuntary"};

class OsCollector final : public Collector {
 public:
  std::string_view name() const override { return "os"; }
  std::span<const std::string_view> metrics() const override { return kOwn; }

  void sample(const Context& ctx, int64_t t) override {
    if (ctx.final) return;
    int64_t threads = 0;
    for (const Proc& p : ctx.tree) {
      auto st = read_stat(p.pid);
      if (!st) continue;
      threads += st->threads;
      auto [it, fresh] = procs_.try_emplace({p.pid, st->start_ticks}, Seen{st->ppid, st->comm, t});
      (void)it;
      (void)fresh;
    }
    if (threads > 0) {
      threads_max_ = std::max(threads_max_, threads);
      ++n_;
    }
  }

  void finish(const Context& ctx, Output& out) override {
    cpu_set_t set;
    CPU_ZERO(&set);
    const double cpus = sched_getaffinity(0, sizeof set, &set) == 0 ? CPU_COUNT(&set)
                                                                   : static_cast<double>(sysconf(_SC_NPROCESSORS_ONLN));
    out.put("os.cpu.logical", cpus);
    out.put("os.processes.observed", static_cast<double>(std::max<std::size_t>(1, procs_.size())), {}, n_);
    if (n_ > 0) out.put("os.threads.sampled_max", static_cast<double>(threads_max_), {}, n_);
    else out.missing("os.threads.sampled_max", Status::Unknown, "no sample: target ended within the first interval");
    out.put("os.context_switches.voluntary", static_cast<double>(ctx.ru.ru_nvcsw));
    out.put("os.context_switches.involuntary", static_cast<double>(ctx.ru.ru_nivcsw));

    // Process tree as nodes and relations (capped), so samples and devices can be traced to processes.
    std::size_t emitted = 0;
    for (const auto& [key, s] : procs_) {
      if (emitted++ >= ctx.max_nodes) break;
      const NodeRef ref = proc_ref(key);
      out.node(ref, s.comm + " (" + std::to_string(key.first) + ")",
               nlohmann::json{{"pid", key.first}, {"ppid", s.ppid}, {"first_seen_s", static_cast<double>(s.t) / 1e9}}.dump());
      if (key.first == ctx.root) {
        out.relations.push_back({ref, run_node(), "part_of", "target process"});
        continue;
      }
      for (const auto& [pk, ps] : procs_)
        if (pk.first == s.ppid) {
          out.relations.push_back({ref, proc_ref(pk), "child_of", "ppid in /proc/<pid>/stat"});
          break;
        }
    }
  }

  void describe(nlohmann::json& env) override {
    utsname u{};
    if (uname(&u) == 0) {
      env["os"] = std::string(u.sysname) + " " + u.release;
      env["arch"] = u.machine;
      env["host"] = u.nodename;
    }
    if (auto ci = read_file("/proc/cpuinfo")) {
      const auto p = ci->find("model name");
      if (p != std::string::npos) {
        const auto c = ci->find(':', p), e = ci->find('\n', p);
        if (c != std::string::npos && c < e) env["cpu"] = ci->substr(c + 2, e - c - 2);
      }
    }
    env["cpus_online"] = sysconf(_SC_NPROCESSORS_ONLN);
    if (auto p = read_file("/proc/sys/kernel/perf_event_paranoid")) env["perf_event_paranoid"] = std::stoi(*p);
    if (std::getenv("WSL_DISTRO_NAME") || read_file("/proc/sys/fs/binfmt_misc/WSLInterop")) env["virt"] = "wsl";
  }

 private:
  struct Seen {
    pid_t ppid;
    std::string comm;
    int64_t t;
  };
  static NodeRef proc_ref(const std::pair<pid_t, uint64_t>& k) {
    return {"process", std::to_string(k.first) + ":" + std::to_string(k.second)};
  }
  std::map<std::pair<pid_t, uint64_t>, Seen> procs_;
  int64_t threads_max_ = 0;
  int64_t n_ = 0;
};

}  // namespace

CollectorPtr make_os_collector() { return std::make_unique<OsCollector>(); }

}  // namespace wz
