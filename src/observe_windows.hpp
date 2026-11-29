#pragma once
// Windows observation of a job object's processes. No driver, no administrator rights, no ETW session.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <memory>

#include "native_run.hpp"

namespace wz {

struct CloseHandleDeleter {
  void operator()(void* h) const {
    if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
  }
};
using UniqueHandle = std::unique_ptr<void, CloseHandleDeleter>;

std::vector<DWORD> job_processes(HANDLE job);
std::string utf8(std::wstring_view text);
std::wstring wide(std::string_view text);

struct WindowsCommand {
  std::wstring application, line;
  std::string error;  // why there is nothing to run
};
WindowsCommand resolve_command(const std::vector<std::string>& argv, const std::wstring& cwd);

std::optional<double> tsc_hz(int64_t tsc0, int64_t ns0);  // null where thread cycle time is not the TSC
int64_t read_tsc();

// Statistical CPU profile: every thread that used 10 ms of CPU is stopped for a few microseconds to read its
// instruction pointer, like Linux task-clock sampling at a lower rate. Runs on its own thread inside wz.
class ThreadProfiler {
 public:
  explicit ThreadProfiler(HANDLE job);
  ~ThreadProfiler();
  void stop();  // before the job closes; idempotent
  void finish(Output& out, std::size_t max_nodes);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// Everything else: memory, I/O, OS facts and cores over the job; GPU, energy and network system-wide.
class JobObserver {
 public:
  JobObserver(HANDLE job, DWORD root_pid, const NativeObserve& what);
  ~JobObserver();
  void sample(int64_t t_ns);        // periodic
  void finish(NativeExit& result);  // after exit, job still open
 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

void describe_windows(json& env);

}  // namespace wz
