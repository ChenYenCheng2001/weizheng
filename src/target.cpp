#include "target.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <string>

namespace wz {
namespace {

[[noreturn]] void sys_fail(const std::string& what) {
  throw std::runtime_error(what + ": " + std::strerror(errno));
}

int open_out(const std::string& path) {
  if (path.empty()) return open("/dev/null", O_WRONLY | O_CLOEXEC);
  return open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
}

// Child side between fork and exec: async-signal-safe calls only.
[[noreturn]] void child(int go, int err, int in, int out, int errfd, const char* cwd, bool nnp, char* const* argv,
                        char* const* envp) {
  setpgid(0, 0);
  struct sigaction dfl {};
  dfl.sa_handler = SIG_DFL;
  for (int sig : {SIGINT, SIGTERM, SIGPIPE, SIGCHLD}) sigaction(sig, &dfl, nullptr);
  sigset_t none;
  sigemptyset(&none);
  sigprocmask(SIG_SETMASK, &none, nullptr);
  int e = 0;
  if (dup2(in, 0) < 0 || dup2(out, 1) < 0 || dup2(errfd, 2) < 0) e = errno;
#ifdef SYS_close_range
  syscall(SYS_close_range, 3U, ~0U, 1U << 2 /* CLOSE_RANGE_CLOEXEC: no fd leaks into the target */);
#endif
  if (!e && cwd && chdir(cwd) != 0) e = errno;
  if (!e && nnp && prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) e = errno;
  char c;
  while (read(go, &c, 1) < 0 && errno == EINTR) {}
  if (!e) {
    execvpe(argv[0], argv, envp);
    e = errno;
  }
  ssize_t ignored = write(err, &e, sizeof e);
  (void)ignored;
  _exit(127);
}

}  // namespace

Target::Target(const SpawnSpec& spec) {
  if (spec.argv.empty()) throw std::runtime_error("empty command");
  std::vector<char*> argv, envp;
  for (const auto& a : spec.argv) argv.push_back(const_cast<char*>(a.c_str()));
  argv.push_back(nullptr);
  for (const auto& e : spec.env) envp.push_back(const_cast<char*>(e.c_str()));
  envp.push_back(nullptr);

  int go[2], err[2];
  if (pipe2(go, O_CLOEXEC) != 0 || pipe2(err, O_CLOEXEC) != 0) sys_fail("pipe");
  const int in = open("/dev/null", O_RDONLY | O_CLOEXEC);
  const int out = open_out(spec.stdout_path);
  const int errfd = open_out(spec.stderr_path);
  if (in < 0 || out < 0 || errfd < 0) sys_fail("open capture files");

  pid_ = fork();
  if (pid_ < 0) sys_fail("fork");
  if (pid_ == 0)
    child(go[0], err[1], in, out, errfd, spec.cwd.empty() ? nullptr : spec.cwd.c_str(), spec.no_new_privs,
          argv.data(), envp.data());

  setpgid(pid_, pid_);  // also done by the child; whichever runs first wins
  close(go[0]);
  close(err[1]);
  close(in);
  close(out);
  close(errfd);
  go_fd_ = go[1];
  err_fd_ = err[0];
  pidfd_ = static_cast<int>(syscall(SYS_pidfd_open, pid_, 0));
}

Target::~Target() {
  if (go_fd_ >= 0) close(go_fd_);
  if (err_fd_ >= 0) close(err_fd_);
  if (!reaped_ && pid_ > 0) {
    kill(-pid_, SIGKILL);
    kill(pid_, SIGKILL);
    int st;
    while (waitpid(pid_, &st, 0) < 0 && errno == EINTR) {}
  }
  if (pidfd_ >= 0) close(pidfd_);
}

void Target::release() {
  char c = 1;
  if (write(go_fd_, &c, 1) != 1) sys_fail("release target");
  close(go_fd_);
  go_fd_ = -1;
  int e = 0;
  ssize_t n;
  while ((n = read(err_fd_, &e, sizeof e)) < 0 && errno == EINTR) {}
  close(err_fd_);
  err_fd_ = -1;
  if (n == static_cast<ssize_t>(sizeof e)) {
    errno = e;
    sys_fail("exec");
  }
}

bool Target::wait_exit(int64_t timeout_ns) {
  auto exited = [&] {
    siginfo_t si{};
    return waitid(P_PID, static_cast<id_t>(pid_), &si, WEXITED | WNOHANG | WNOWAIT) == 0 && si.si_pid == pid_;
  };
  if (exited()) return true;
  if (timeout_ns <= 0) return false;
  if (pidfd_ >= 0) {
    pollfd p{pidfd_, POLLIN, 0};
    timespec ts{static_cast<time_t>(timeout_ns / 1'000'000'000), static_cast<long>(timeout_ns % 1'000'000'000)};
    ppoll(&p, 1, &ts, nullptr);
  } else {
    timespec ts{0, static_cast<long>(std::min<int64_t>(timeout_ns, 2'000'000))};
    nanosleep(&ts, nullptr);
  }
  return exited();
}

void Target::signal_group(int sig) const {
  if (kill(-pid_, sig) != 0) kill(pid_, sig);
}

ExitInfo Target::reap() {
  ExitInfo info;
  int st = 0;
  while (wait4(pid_, &st, 0, &info.ru) < 0) {
    if (errno != EINTR) sys_fail("wait4");
  }
  reaped_ = true;
  if (WIFEXITED(st)) info.exit_code = WEXITSTATUS(st);
  if (WIFSIGNALED(st)) info.term_signal = WTERMSIG(st);
  return info;
}

}  // namespace wz
