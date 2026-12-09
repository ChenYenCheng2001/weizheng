#pragma once
// Native collectors observe a target process tree and return an Output.
// They never touch the database; collect.cpp owns persistence.

#ifndef _WIN32
#include <sys/resource.h>
#include <sys/types.h>
#endif

#include <cstdint>
#include <fstream>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "../types.hpp"

namespace wz {

#ifdef _WIN32
using pid_t = int;
#endif

struct Proc {
  pid_t pid = 0;
  uint64_t start_ticks = 0;  // /proc/<pid>/stat starttime, guards against pid reuse
  bool operator==(const Proc&) const = default;
};

struct Context {
  pid_t root = -1;
  std::vector<Proc> tree;       // live processes, root first; refreshed before every sample
  int64_t t0 = 0;               // CLOCK_MONOTONIC at release (exec)
  int64_t interval_ns = 100'000'000;
  std::string probe_dir;        // per-repetition scratch dir for probe output
  std::string probe_lib_dir;    // where libwz_*.so live ("" if unknown)
  std::size_t max_nodes = 100;  // per node kind
  bool final = false;           // final sample: root is a zombie, descendants may be orphans
  int64_t wall_ns = 0;          // valid in finish()
#ifndef _WIN32
  struct rusage ru {};          // valid in finish(): root + descendants it reaped
#endif
  // /proc/self/io around wait4(): reaping folds the child's I/O accounting into ours.
  // [0],[1]: two back-to-back reads (cost of one read), [2]: before reap, [3]: after reap.
  std::string self_io[4];
};

class Collector {
 public:
  virtual ~Collector() = default;
  virtual std::string_view name() const = 0;
  virtual bool deep() const { return false; }
  // Why turning this deep collector on would observe nothing ("" when it can run): its unknowns then say that
  // instead of "off (--deep=...)".
  virtual std::string unavailable(const Context&) const { return {}; }
  // Metrics this collector is responsible for. Unemitted ones become explicit unknowns.
  virtual std::span<const std::string_view> metrics() const = 0;
  virtual void prepare(std::vector<std::string>& /*env*/, const Context&) {}  // before fork
  virtual void start(const Context&) {}                                       // forked, before exec
  virtual void sample(const Context&, int64_t /*t_ns*/) {}                    // periodic + final
  virtual void finish(const Context&, Output&) = 0;                           // after reap
  virtual void describe(nlohmann::json& /*env*/) {}                           // environment facts
};

using CollectorPtr = std::unique_ptr<Collector>;

std::vector<CollectorPtr> make_collectors();  // every collector, fixed order (collect.cpp)

CollectorPtr make_cpu_collector();
CollectorPtr make_memory_collector();
CollectorPtr make_alloc_collector();
CollectorPtr make_gpu_collector();
CollectorPtr make_cuda_collector();
CollectorPtr make_io_collector();
CollectorPtr make_network_collector();
CollectorPtr make_energy_collector();
CollectorPtr make_os_collector();
CollectorPtr make_instruction_collector();
CollectorPtr make_profile_collector();

// ---- small shared helpers ----

inline std::optional<std::string> read_file(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return std::nullopt;
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

struct ProcStat {
  std::string comm;
  char state = '?';
  pid_t ppid = 0;
  uint64_t utime = 0, stime = 0, cutime = 0, cstime = 0;  // clock ticks
  int64_t threads = 0;
  uint64_t start_ticks = 0;
};

inline std::optional<ProcStat> read_stat(pid_t pid) {
  auto s = read_file("/proc/" + std::to_string(pid) + "/stat");
  if (!s) return std::nullopt;
  const auto lp = s->find('('), rp = s->rfind(')');
  if (lp == std::string::npos || rp == std::string::npos || rp < lp) return std::nullopt;
  std::istringstream in(s->substr(rp + 2));
  ProcStat st;
  st.comm = s->substr(lp + 1, rp - lp - 1);
  std::string tok;
  in >> st.state >> st.ppid;
  for (int field = 5; field <= 13 && in >> tok; ++field) {}
  in >> st.utime >> st.stime >> st.cutime >> st.cstime;
  in >> tok >> tok >> st.threads >> tok >> st.start_ticks;
  if (!in) return std::nullopt;
  return st;
}

// "Key:   123 kB" lines from /proc/<pid>/status or /proc/meminfo, returned in bytes.
inline std::optional<uint64_t> kb_field(const std::string& text, std::string_view key) {
  std::size_t p = 0;
  while ((p = text.find(key, p)) != std::string::npos) {
    if ((p == 0 || text[p - 1] == '\n') && p + key.size() < text.size() && text[p + key.size()] == ':') {
      return std::stoull(text.substr(p + key.size() + 1)) * 1024;
    }
    p += key.size();
  }
  return std::nullopt;
}

inline void set_env(std::vector<std::string>& env, std::string_view key, const std::string& value,
                    bool prepend_list = false) {
  const std::string prefix = std::string(key) + "=";
  for (auto& e : env) {
    if (e.compare(0, prefix.size(), prefix) == 0) {
      e = prefix + (prepend_list && e.size() > prefix.size() ? value + ":" + e.substr(prefix.size()) : value);
      return;
    }
  }
  env.push_back(prefix + value);
}

// NVML names processes by their id in the initial PID namespace. In any other one the same number is another process.
inline bool initial_pid_namespace(std::string_view link) { return link == "pid:[4026531836]"; }  // PROC_PID_INIT_INO

inline NodeRef device_node(unsigned index) { return {"device", "gpu:" + std::to_string(index)}; }

}  // namespace wz
