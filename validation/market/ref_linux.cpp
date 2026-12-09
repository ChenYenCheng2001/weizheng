// Reference launcher for Linux, independent of wz: starts a command, waits, prints wall, CPU and peak RSS as JSON,
// as ref.cpp does on Windows. Its wall runs from just before fork to the end of the process (CLOCK_MONOTONIC).
//   ref_linux COMMAND ARGS...        (stdin, stdout and stderr of the command are /dev/null)
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <cstdio>

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  timespec a{}, b{};
  clock_gettime(CLOCK_MONOTONIC, &a);
  const pid_t pid = fork();
  if (pid < 0) return 2;
  if (pid == 0) {
    const int null = open("/dev/null", O_RDWR);
    dup2(null, 0);
    dup2(null, 1);
    dup2(null, 2);
    execvp(argv[1], argv + 1);
    _exit(127);
  }
  int status = 0;
  rusage ru{};
  if (wait4(pid, &status, 0, &ru) != pid) return 2;
  clock_gettime(CLOCK_MONOTONIC, &b);
  const double wall = static_cast<double>(b.tv_sec - a.tv_sec) + static_cast<double>(b.tv_nsec - a.tv_nsec) / 1e9;
  const auto sec = [](timeval t) { return static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_usec) / 1e6; };
  std::printf("{\"wall\": %.6f, \"cpu\": %.6f, \"peak\": %lld, \"exit\": %d}\n", wall, sec(ru.ru_utime) + sec(ru.ru_stime),
              static_cast<long long>(ru.ru_maxrss) * 1024, WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status));
  return 0;
}
