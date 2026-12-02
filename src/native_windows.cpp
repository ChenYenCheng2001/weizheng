#include "observe_windows.hpp"

#include <psapi.h>

#include <algorithm>
#include <bit>
#include <cwchar>
#include <cwctype>
#include <map>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <stdexcept>
#include <thread>

#include "clock.hpp"
#include "detours.h"

namespace wz {
namespace {

struct Handle {
  HANDLE value;
  ~Handle() {
    if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
  }
};

double seconds(FILETIME time) {
  ULARGE_INTEGER ticks{};
  ticks.LowPart = time.dwLowDateTime;
  ticks.HighPart = time.dwHighDateTime;
  return static_cast<double>(ticks.QuadPart) / 1e7;
}

// Samples on its own thread, so that a slow sample never delays noticing the target's exit.
class Sampler {
 public:
  Sampler(JobObserver& observer, RunProcesses& processes, int64_t t0, int64_t interval_ns)
      : thread_([this, &observer, &processes, t0, interval_ns] {
          std::unique_lock lock(mutex_);
          // The first processes outside the job, so that a run shorter than one interval is seen too.
          for (const int64_t early : {int64_t{20'000'000}, int64_t{50'000'000}}) {
            const auto wait = std::chrono::nanoseconds(early - (mono_ns() - t0));
            if (early >= interval_ns) break;
            if (stop_.wait_for(lock, std::max(wait, std::chrono::nanoseconds(0)), [this] { return stopped_; })) return;
            processes.scan();
          }
          for (auto next = std::chrono::nanoseconds(interval_ns);; next += std::chrono::nanoseconds(interval_ns)) {
            const auto wait = next - std::chrono::nanoseconds(mono_ns() - t0);
            if (stop_.wait_for(lock, std::max(wait, std::chrono::nanoseconds(0)), [this] { return stopped_; })) return;
            observer.sample(mono_ns() - t0);
          }
        }) {}
  ~Sampler() {
    {
      const std::lock_guard lock(mutex_);
      stopped_ = true;
    }
    stop_.notify_one();
    thread_.join();
  }

 private:
  std::mutex mutex_;
  std::condition_variable stop_;
  bool stopped_ = false;
  std::thread thread_;
};

}  // namespace

NativeExit run_native(const CollectArgs& args, double timeout_s, const std::filesystem::path& stdout_path,
                      const std::filesystem::path& stderr_path, const NativeObserve* observe) {
  NativeExit out;
  out.started_ns = mono_ns();
  auto fail = [&](DWORD error) {
    out.status = "error";
    out.exit_code = 127;
    out.error = "Windows process error " + std::to_string(error);
    return out;
  };
  const auto cwd = wide(args.cwd);
  WindowsCommand command = resolve_command(args.command, cwd);
  if (!command.error.empty()) {
    fail(ERROR_FILE_NOT_FOUND);
    out.error = command.error;
    return out;
  }

  SECURITY_ATTRIBUTES inheritable{sizeof(inheritable), nullptr, TRUE};
  Handle input{CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inheritable, OPEN_EXISTING, 0, nullptr)};
  if (input.value == INVALID_HANDLE_VALUE) return fail(GetLastError());
  Handle output{CreateFileW(stdout_path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inheritable, CREATE_ALWAYS, 0, nullptr)};
  if (output.value == INVALID_HANDLE_VALUE) return fail(GetLastError());
  Handle error{CreateFileW(stderr_path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inheritable, CREATE_ALWAYS, 0, nullptr)};
  if (error.value == INVALID_HANDLE_VALUE) return fail(GetLastError());
  Handle job{CreateJobObjectW(nullptr, nullptr)};
  if (!job.value) return fail(GetLastError());
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
#ifdef WZ_TEST_BREAKAWAY  // a test stands in for the packaged programs that Windows starts outside the job
  limits.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_BREAKAWAY_OK;
#endif
  if (!SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
    return fail(GetLastError());

  SIZE_T attribute_size = 0;
  InitializeProcThreadAttributeList(nullptr, 1, 0, &attribute_size);
  if (attribute_size == 0) return fail(GetLastError());
  std::vector<std::max_align_t> storage((attribute_size + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
  auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
  if (!InitializeProcThreadAttributeList(attributes, 1, 0, &attribute_size)) return fail(GetLastError());
  struct DeleteAttributes {
    LPPROC_THREAD_ATTRIBUTE_LIST attributes;
    ~DeleteAttributes() { DeleteProcThreadAttributeList(attributes); }
  } cleanup{attributes};
  HANDLE stdio[] = {input.value, output.value, error.value};
  if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, stdio, sizeof(stdio), nullptr, nullptr))
    return fail(GetLastError());

  // The environment of wz, with what the probes add.
  std::wstring environment;
  if (observe && !observe->env.empty()) {
    auto upper = [](std::wstring s) {
      for (auto& c : s) c = static_cast<wchar_t>(towupper(c));
      return s;
    };
    std::map<std::wstring, std::wstring> order;
    if (wchar_t* block = GetEnvironmentStringsW()) {
      for (const wchar_t* p = block; *p; p += wcslen(p) + 1) {
        const std::wstring e = p;
        const auto eq = e.find(L'=', 1);  // names such as "=C:" start with '='
        if (eq != std::wstring::npos) order[upper(e.substr(0, eq))] = e;
      }
      FreeEnvironmentStringsW(block);
    }
    for (const auto& e : observe->env) {
      const std::wstring w = wide(e);
      const auto eq = w.find(L'=');
      if (eq != std::wstring::npos) order[upper(w.substr(0, eq))] = w;
    }
    for (const auto& [name, e] : order) environment += e + L'\0';
    environment += L'\0';
  }

  STARTUPINFOEXW startup{};
  startup.StartupInfo.cb = sizeof(startup);
  startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
  startup.StartupInfo.hStdInput = input.value;
  startup.StartupInfo.hStdOutput = output.value;
  startup.StartupInfo.hStdError = error.value;
  startup.lpAttributeList = attributes;
  PROCESS_INFORMATION child{};
  // A DLL to add to the program's imports (the heap probe). Detours takes a narrow path, so the short form of it.
  std::string inject;
  if (observe)
    for (const auto& e : observe->env)
      if (e.rfind("WZ_INJECT_DLL=", 0) == 0) {
        const std::wstring path = wide(e.substr(14));
        wchar_t shorter[MAX_PATH] = {};
        const DWORD n = GetShortPathNameW(path.c_str(), shorter, MAX_PATH);
        inject = utf8(n && n < MAX_PATH ? std::wstring(shorter, n) : path);
      }
  constexpr DWORD kFlags = EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED | CREATE_NEW_PROCESS_GROUP | CREATE_UNICODE_ENVIRONMENT;
  void* const block = environment.empty() ? nullptr : environment.data();
  const BOOL started =
      inject.empty()
          ? CreateProcessW(command.application.c_str(), command.line.data(), nullptr, nullptr, TRUE, kFlags, block, cwd.c_str(),
                           &startup.StartupInfo, &child)
          : DetourCreateProcessWithDllExW(command.application.c_str(), command.line.data(), nullptr, nullptr, TRUE, kFlags, block,
                                          cwd.c_str(), &startup.StartupInfo, &child, inject.c_str(), nullptr);
  if (!started) return fail(GetLastError());
  Handle process{child.hProcess};
  Handle thread{child.hThread};
  if (!AssignProcessToJobObject(job.value, process.value)) {
    const auto code = GetLastError();
    TerminateProcess(process.value, 127);
    WaitForSingleObject(process.value, INFINITE);
    return fail(code);
  }
  // Destroyed before the job: the profiler has to let go of every thread first.
  std::optional<RunProcesses> processes;
  std::optional<JobObserver> observer;
  std::optional<ThreadProfiler> profiler;
  if (observe) {
    processes.emplace(job.value, child.dwProcessId);
    observer.emplace(job.value, child.dwProcessId, *observe, *processes);
    if (!observe->collector_on || observe->collector_on("profile")) profiler.emplace(*processes);
  }
  out.started_ns = mono_ns();
  if (ResumeThread(thread.value) == static_cast<DWORD>(-1)) return fail(GetLastError());
  std::optional<Sampler> sampler;
  if (observer) sampler.emplace(*observer, *processes, out.started_ns, observe->interval_ns);
  auto sample_memory = [&] {
    PROCESS_MEMORY_COUNTERS memory{};
    if (GetProcessMemoryInfo(process.value, &memory, sizeof(memory)) && memory.PeakWorkingSetSize > 0)
      out.peak_rss_bytes = std::max(out.peak_rss_bytes.value_or(0), static_cast<double>(memory.PeakWorkingSetSize));
  };
  for (;;) {
    sample_memory();
    const auto wait = WaitForSingleObject(process.value, 2);
    if (wait == WAIT_OBJECT_0) break;
    if (wait != WAIT_TIMEOUT) return fail(GetLastError());
    if (g_interrupted || (timeout_s > 0 && static_cast<double>(mono_ns() - out.started_ns) / 1e9 >= timeout_s)) {
      out.status = g_interrupted ? "interrupted" : "timeout";
      if (!TerminateJobObject(job.value, 124)) return fail(GetLastError());
      if (processes) processes->terminate_outside();
      if (WaitForSingleObject(process.value, INFINITE) != WAIT_OBJECT_0) return fail(GetLastError());
      break;
    }
  }
  out.wall_ns = mono_ns() - out.started_ns;
  sample_memory();
  FILETIME created{}, exited{}, system{}, user{};
  if (GetProcessTimes(process.value, &created, &exited, &system, &user)) {
    out.user_s = seconds(user);
    out.system_s = seconds(system);
  }
  sampler.reset();
  if (profiler) profiler->finish(out.out, out.notes, observe->max_nodes, args.cwd);
  if (observer) observer->finish(out);
  DWORD code = 0;
  if (!GetExitCodeProcess(process.value, &code)) return fail(GetLastError());
  out.exit_code = static_cast<int>(std::bit_cast<std::int32_t>(code));
  if (out.status == "ok" && code != 0) out.status = "failed";
  return out;
}

}  // namespace wz
