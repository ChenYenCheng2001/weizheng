#include "native_run.hpp"

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cerrno>
#include <cstring>
#include <thread>

#include "clock.hpp"

extern char** environ;

namespace wz {

NativeExit run_native(const CollectArgs& args, double timeout_s, const std::filesystem::path& stdout_path,
                      const std::filesystem::path& stderr_path, const NativeObserve*) {
  NativeExit out;
  out.started_ns = mono_ns();
  auto fail = [&](int error) {
    out.status = "error";
    out.exit_code = 127;
    out.error = std::strerror(error);
    return out;
  };
  std::vector<char*> argv;
  for (const auto& arg : args.command) argv.push_back(const_cast<char*>(arg.c_str()));
  argv.push_back(nullptr);

  posix_spawn_file_actions_t files;
  int rc = posix_spawn_file_actions_init(&files);
  if (rc != 0) return fail(rc);
  posix_spawnattr_t attrs;
  rc = posix_spawnattr_init(&attrs);
  if (rc == 0) {
    rc = posix_spawnattr_setpgroup(&attrs, 0);
    if (!rc) rc = posix_spawnattr_setflags(&attrs, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_RESETIDS);
    if (!rc) rc = posix_spawn_file_actions_addchdir_np(&files, args.cwd.c_str());
    if (!rc) rc = posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    if (!rc) rc = posix_spawn_file_actions_addopen(&files, STDOUT_FILENO, stdout_path.c_str(),
                                                  O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (!rc) rc = posix_spawn_file_actions_addopen(&files, STDERR_FILENO, stderr_path.c_str(),
                                                  O_WRONLY | O_CREAT | O_TRUNC, 0600);
  } else {
    posix_spawn_file_actions_destroy(&files);
    return fail(rc);
  }
  pid_t pid = 0;
  out.started_ns = mono_ns();
  if (!rc) rc = posix_spawnp(&pid, argv[0], &files, &attrs, argv.data(), environ);
  posix_spawnattr_destroy(&attrs);
  posix_spawn_file_actions_destroy(&files);
  if (rc != 0) return fail(rc);

  int status = 0;
  rusage usage{};
  for (;;) {
    const auto waited = wait4(pid, &status, WNOHANG, &usage);
    if (waited == pid) break;
    if (waited < 0 && errno != EINTR) return fail(errno);
    if (g_interrupted || (timeout_s > 0 && static_cast<double>(mono_ns() - out.started_ns) / 1e9 >= timeout_s)) {
      out.status = g_interrupted ? "interrupted" : "timeout";
      kill(-pid, SIGKILL);
      pid_t reaped;
      do {
        reaped = wait4(pid, &status, 0, &usage);
      } while (reaped < 0 && errno == EINTR);
      if (reaped < 0) return fail(errno);
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  out.wall_ns = mono_ns() - out.started_ns;
  if (WIFSIGNALED(status)) out.signal = WTERMSIG(status);
  else if (WIFEXITED(status)) out.exit_code = WEXITSTATUS(status);
  if (out.status == "ok" && (out.signal || out.exit_code != 0)) out.status = "failed";
  auto seconds = [](const timeval& v) {
    return static_cast<double>(v.tv_sec) + static_cast<double>(v.tv_usec) / 1e6;
  };
  out.user_s = seconds(usage.ru_utime);
  out.system_s = seconds(usage.ru_stime);
  if (usage.ru_maxrss > 0) out.peak_rss_bytes = static_cast<double>(usage.ru_maxrss);
  return out;
}

}  // namespace wz
