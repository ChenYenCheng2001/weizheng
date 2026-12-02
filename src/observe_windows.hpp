#pragma once
// Windows observation of a job object's processes. No driver, no administrator rights, no ETW session.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "native_run.hpp"

namespace wz {

struct CloseHandleDeleter {
  void operator()(void* h) const {
    if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
  }
};
using UniqueHandle = std::unique_ptr<void, CloseHandleDeleter>;

std::string utf8(std::wstring_view text);
std::wstring wide(std::string_view text);

struct WindowsCommand {
  std::wstring application, line;
  std::string error;  // why there is nothing to run
};
WindowsCommand resolve_command(const std::vector<std::string>& argv, const std::wstring& cwd);

std::optional<double> tsc_hz(int64_t tsc0, int64_t ns0);  // null where thread cycle time is not the TSC
int64_t read_tsc();

// The processes of a run: those in the job, and descendants outside it. Windows starts a packaged program (such as Microsoft Store
// Python) outside the job of the program that starts it, with all that it starts in turn. Those are found by parent id in system
// snapshots, so one that lives shorter than the time between two snapshots is missed. Handles stay open: a process id is not reused
// while one is, and times, memory peaks and I/O counts can be read after the exit.
class RunProcesses {
 public:
  struct Process {
    UniqueHandle handle;
    DWORD parent = 0;
    std::string name;  // empty until a snapshot has it
    bool outside = false;
  };
  struct Entry {  // of a system snapshot
    DWORD pid, parent, threads;
    std::string name;
  };
  RunProcesses(HANDLE job, DWORD root);
  std::vector<Entry> scan();             // what is running now; one thread at a time
  std::vector<DWORD> running() const;    // any thread
  void terminate_outside() const;        // any thread; the job ends the others
  const std::map<DWORD, Process>& seen() const { return seen_; }  // from the scanning thread, or when it has ended

 private:
  bool add(DWORD pid, DWORD parent, bool check_parent);
  HANDLE job_;
  mutable std::mutex mutex_;  // scan() changes seen_, other threads read it
  std::map<DWORD, Process> seen_;
};

// Statistical CPU profile: every thread that used 10 ms of CPU is stopped for a few microseconds to read its
// instruction pointer, like Linux task-clock sampling at a lower rate. Runs on its own thread inside wz.
class ThreadProfiler {
 public:
  explicit ThreadProfiler(const RunProcesses& processes);
  ~ThreadProfiler();
  void stop();  // before the job closes; idempotent
  // cwd: Python files under it are named by their path from there, others by their file name.
  void finish(Output& out, std::vector<std::string>& notes, std::size_t max_nodes, const std::string& cwd = {});

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// Everything else: memory, I/O, OS facts and cores over the job; GPU, energy and network system-wide.
class JobObserver {
 public:
  JobObserver(HANDLE job, DWORD root_pid, const NativeObserve& what, RunProcesses& processes);
  ~JobObserver();
  void sample(int64_t t_ns);        // periodic
  void finish(NativeExit& result);  // after exit, job still open
 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

void describe_windows(json& env);

}  // namespace wz
