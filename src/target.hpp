#pragma once

#include <sys/resource.h>
#include <sys/types.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace wz {

struct SpawnSpec {
  std::vector<std::string> argv;
  std::string cwd;                 // empty: inherit
  std::vector<std::string> env;    // complete environment, KEY=VALUE
  std::string stdout_path, stderr_path;
  bool no_new_privs = false;       // kernel-enforced: setuid binaries cannot gain privileges
};

struct ExitInfo {
  std::optional<int> exit_code, term_signal;
  struct rusage ru {};
  // /proc/self/io of the spawner that reaped it: three reads before wait4, one after (reaping adds the target's I/O)
  std::optional<std::array<std::string, 4>> reaper_io;
};

// fork() now; the child waits in its own process group until release() lets it exec.
class Target {
 public:
  explicit Target(const SpawnSpec& spec);
  ~Target();
  Target(const Target&) = delete;
  Target& operator=(const Target&) = delete;

  pid_t pid() const { return pid_; }
  void release();                    // exec; throws if exec failed (errno in message)
  bool wait_exit(int64_t timeout_ns); // true once exited (zombie, still unreaped)
  void signal_group(int sig) const;
  ExitInfo reap();

 private:
  pid_t pid_ = -1;
  int go_fd_ = -1;    // parent -> child: release
  int err_fd_ = -1;   // child -> parent: exec errno (CLOEXEC, EOF on success)
  int pidfd_ = -1;
  bool reaped_ = false;
  bool spawned_ = false;  // forked by the spawner, not by wz
};

// `wz __spawner FD`: the small process that forks targets (see target.cpp).
int spawner_main(int sock);

}  // namespace wz
