#include "target.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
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

// ---- spawner ----
// The target is forked from a small process of its own. A fork copies the parent's resident memory into the child, and
// Linux keeps that size in the child's peak RSS (ru_maxrss) across exec: once NVML was loaded, wz held ~20 MiB (WSL),
// and that was the rss.peak of `true`. The spawner is wz executed anew, so it holds next to nothing; it forks each
// target, gives wz its pid, and reaps it for wz. Without pidfd (Linux before 5.3) wz forks the target itself.
enum : uint32_t { kSpawn = 1, kReap = 2 };

bool write_all(int fd, const void* p, std::size_t n) {
  const char* c = static_cast<const char*>(p);
  while (n > 0) {
    const ssize_t w = send(fd, c, n, MSG_NOSIGNAL);  // the spawner gone is an error, not SIGPIPE
    if (w < 0 && errno == EINTR) continue;
    if (w <= 0) return false;
    c += w;
    n -= static_cast<std::size_t>(w);
  }
  return true;
}

bool read_all(int fd, void* p, std::size_t n) {
  char* c = static_cast<char*>(p);
  while (n > 0) {
    const ssize_t r = read(fd, c, n);
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) return false;
    c += r;
    n -= static_cast<std::size_t>(r);
  }
  return true;
}

// One message: type and length, the fds riding on its first byte, then the body.
bool send_msg(int sock, uint32_t type, const std::string& body, const int* fds = nullptr, int nfds = 0) {
  uint32_t head[2] = {type, static_cast<uint32_t>(body.size())};
  iovec iov{head, sizeof head};
  msghdr m{};
  m.msg_iov = &iov;
  m.msg_iovlen = 1;
  alignas(cmsghdr) char ctl[CMSG_SPACE(sizeof(int) * 8)] = {};
  if (nfds > 0) {
    m.msg_control = ctl;
    m.msg_controllen = CMSG_SPACE(sizeof(int) * static_cast<std::size_t>(nfds));
    cmsghdr* c = CMSG_FIRSTHDR(&m);
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(sizeof(int) * static_cast<std::size_t>(nfds));
    std::memcpy(CMSG_DATA(c), fds, sizeof(int) * static_cast<std::size_t>(nfds));
  }
  ssize_t w;
  while ((w = sendmsg(sock, &m, MSG_NOSIGNAL)) < 0 && errno == EINTR) {}
  if (w <= 0) return false;
  if (static_cast<std::size_t>(w) < sizeof head && !write_all(sock, reinterpret_cast<char*>(head) + w, sizeof head - static_cast<std::size_t>(w)))
    return false;
  return write_all(sock, body.data(), body.size());
}

bool recv_msg(int sock, uint32_t& type, std::string& body, std::vector<int>& fds) {
  uint32_t head[2];
  iovec iov{head, sizeof head};
  msghdr m{};
  m.msg_iov = &iov;
  m.msg_iovlen = 1;
  alignas(cmsghdr) char ctl[CMSG_SPACE(sizeof(int) * 8)] = {};
  m.msg_control = ctl;
  m.msg_controllen = sizeof ctl;
  ssize_t r;
  while ((r = recvmsg(sock, &m, MSG_CMSG_CLOEXEC)) < 0 && errno == EINTR) {}
  if (r <= 0) return false;
  for (cmsghdr* c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c))
    if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
      const std::size_t n = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
      fds.resize(n);
      std::memcpy(fds.data(), CMSG_DATA(c), n * sizeof(int));
    }
  if (static_cast<std::size_t>(r) < sizeof head && !read_all(sock, reinterpret_cast<char*>(head) + r, sizeof head - static_cast<std::size_t>(r)))
    return false;
  type = head[0];
  body.resize(head[1]);
  return read_all(sock, body.data(), body.size());
}

void put_str(std::string& b, const std::string& s) {
  const uint32_t n = static_cast<uint32_t>(s.size());
  b.append(reinterpret_cast<const char*>(&n), sizeof n);
  b += s;
}

bool get_str(const std::string& b, std::size_t& at, std::string& s) {
  uint32_t n;
  if (at + sizeof n > b.size()) return false;
  std::memcpy(&n, b.data() + at, sizeof n);
  at += sizeof n;
  if (at + n > b.size()) return false;
  s.assign(b, at, n);
  at += n;
  return true;
}

std::string read_self_io() {
  std::string s;
  const int fd = open("/proc/self/io", O_RDONLY | O_CLOEXEC);
  if (fd < 0) return s;
  char buf[512];
  ssize_t n;
  while ((n = read(fd, buf, sizeof buf)) > 0) s.append(buf, static_cast<std::size_t>(n));
  close(fd);
  return s;
}

struct Spawner {
  int sock = -1;  // -1: fork targets directly
  std::mutex m;
};

Spawner& spawner() {
  static Spawner s;
  static std::once_flag once;
  std::call_once(once, [] {
    if (std::getenv("WZ_NO_SPAWNER")) return;
    const int self = static_cast<int>(syscall(SYS_pidfd_open, getpid(), 0));
    if (self < 0) return;  // waiting for a process that is not a child needs pidfd
    close(self);
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0) return;
    char fd[16];
    std::snprintf(fd, sizeof fd, "%d", sv[1]);
    char name[] = "wz-spawner", mode[] = "__spawner";
    char* const args[] = {name, mode, fd, nullptr};
    const pid_t p = fork();
    if (p == 0) {  // async-signal-safe calls only: wz may have threads by now
      fcntl(sv[1], F_SETFD, 0);
      execv("/proc/self/exe", args);
      _exit(127);
    }
    close(sv[1]);
    if (p < 0) {
      close(sv[0]);
      return;
    }
    s.sock = sv[0];
  });
  return s;
}

}  // namespace

int spawner_main(int sock) {
  signal(SIGINT, SIG_IGN);  // Ctrl-C reaches wz, which stops the target; the spawner still has to reap it
  signal(SIGTERM, SIG_IGN);
  signal(SIGPIPE, SIG_IGN);
  signal(SIGCHLD, SIG_DFL);
  fcntl(sock, F_SETFD, FD_CLOEXEC);
  for (;;) {
    uint32_t type = 0;
    std::string body;
    std::vector<int> fds;
    if (!recv_msg(sock, type, body, fds)) return 0;  // wz has ended
    std::string reply;
    if (type == kSpawn && fds.size() == 5 && !body.empty()) {
      std::size_t at = 1;
      std::string cwd, x;
      std::vector<std::string> argv, env;
      uint32_t nargs = 0;
      bool ok = get_str(body, at, cwd) && get_str(body, at, x) && x.size() == sizeof nargs;
      if (ok) std::memcpy(&nargs, x.data(), sizeof nargs);
      for (uint32_t i = 0; ok && i < nargs; ++i) ok = get_str(body, at, argv.emplace_back());
      while (ok && at < body.size()) ok = get_str(body, at, env.emplace_back());
      int32_t pid = -EINVAL;
      if (ok && !argv.empty()) {
        std::vector<char*> av, ev;
        for (auto& a : argv) av.push_back(a.data());
        av.push_back(nullptr);
        for (auto& e : env) ev.push_back(e.data());
        ev.push_back(nullptr);
        const pid_t c = fork();
        if (c == 0) child(fds[0], fds[1], fds[2], fds[3], fds[4], cwd.empty() ? nullptr : cwd.c_str(), body[0] != 0, av.data(), ev.data());
        pid = c > 0 ? c : -errno;
        if (c > 0) setpgid(c, c);  // also done by the child; whichever runs first wins
      }
      for (int f : fds) close(f);
      reply.assign(reinterpret_cast<const char*>(&pid), sizeof pid);
    } else if (type == kReap && body.size() == sizeof(int32_t)) {
      int32_t pid;
      std::memcpy(&pid, body.data(), sizeof pid);
      int st = 0;
      struct rusage ru {};
      int32_t e = 0;
      std::string io[4];
      for (int i = 0; i < 3; ++i) io[i] = read_self_io();
      while (wait4(pid, &st, 0, &ru) < 0) {
        if (errno != EINTR) {
          e = errno;
          break;
        }
      }
      reply.append(reinterpret_cast<const char*>(&e), sizeof e);
      reply.append(reinterpret_cast<const char*>(&st), sizeof st);
      reply.append(reinterpret_cast<const char*>(&ru), sizeof ru);
      io[3] = read_self_io();
      for (const auto& x : io) put_str(reply, x);
    } else {
      for (int f : fds) close(f);
    }
    if (!send_msg(sock, type, reply)) return 0;
  }
}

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

  Spawner& sp = spawner();
  if (sp.sock >= 0) {
    std::string body(1, static_cast<char>(spec.no_new_privs ? 1 : 0));
    std::string cwd = spec.cwd;
    if (cwd.empty())  // the spawner's own may differ by now
      if (char* c = getcwd(nullptr, 0)) {
        cwd = c;
        std::free(c);
      }
    put_str(body, cwd);
    const uint32_t nargs = static_cast<uint32_t>(spec.argv.size());
    put_str(body, std::string(reinterpret_cast<const char*>(&nargs), sizeof nargs));
    for (const auto& a : spec.argv) put_str(body, a);
    for (const auto& e : spec.env) put_str(body, e);
    const int fds[5] = {go[0], err[1], in, out, errfd};
    std::lock_guard lock(sp.m);
    uint32_t type = 0;
    std::string reply;
    std::vector<int> none;
    if (send_msg(sp.sock, kSpawn, body, fds, 5) && recv_msg(sp.sock, type, reply, none) && reply.size() == sizeof(int32_t)) {
      int32_t pid;
      std::memcpy(&pid, reply.data(), sizeof pid);
      if (pid < 0) {
        errno = -pid;
        sys_fail("fork");
      }
      pid_ = pid;
      spawned_ = true;
    } else {  // no spawner after all: fork here, as before
      close(sp.sock);
      sp.sock = -1;
    }
  }
  if (!spawned_) {
    pid_ = fork();
    if (pid_ < 0) sys_fail("fork");
    if (pid_ == 0)
      child(go[0], err[1], in, out, errfd, spec.cwd.empty() ? nullptr : spec.cwd.c_str(), spec.no_new_privs,
            argv.data(), envp.data());
    setpgid(pid_, pid_);  // also done by the child; whichever runs first wins
  }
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
    if (spawned_) {
      try {
        reap();
      } catch (...) {
      }
    } else {
      int st;
      while (waitpid(pid_, &st, 0) < 0 && errno == EINTR) {}
    }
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
    if (spawned_) {  // not our child: its pidfd turns readable when it exits
      pollfd p{pidfd_, POLLIN, 0};
      return poll(&p, 1, 0) > 0;
    }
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
  if (spawned_) {
    Spawner& sp = spawner();
    std::lock_guard lock(sp.m);
    const int32_t pid = pid_;
    uint32_t type = 0;
    std::string reply;
    std::vector<int> none;
    if (!send_msg(sp.sock, kReap, std::string(reinterpret_cast<const char*>(&pid), sizeof pid)) ||
        !recv_msg(sp.sock, type, reply, none) || reply.size() < sizeof(int32_t) + sizeof st + sizeof info.ru)
      throw std::runtime_error("spawner: no answer");
    int32_t e;
    std::memcpy(&e, reply.data(), sizeof e);
    std::memcpy(&st, reply.data() + sizeof e, sizeof st);
    std::memcpy(&info.ru, reply.data() + sizeof e + sizeof st, sizeof info.ru);
    std::size_t at = sizeof e + sizeof st + sizeof info.ru;
    std::array<std::string, 4> io;
    bool ok = true;
    for (auto& x : io) ok = ok && get_str(reply, at, x);
    if (ok) info.reaper_io = std::move(io);
    reaped_ = true;
    if (e) {
      errno = e;
      sys_fail("wait4");
    }
  } else {
    while (wait4(pid_, &st, 0, &info.ru) < 0) {
      if (errno != EINTR) sys_fail("wait4");
    }
  }
  reaped_ = true;
  if (WIFEXITED(st)) info.exit_code = WEXITSTATUS(st);
  if (WIFSIGNALED(st)) info.term_signal = WTERMSIG(st);
  return info;
}

}  // namespace wz
