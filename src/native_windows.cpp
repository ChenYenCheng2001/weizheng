#include "observe_windows.hpp"

#include <psapi.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <stdexcept>
#include <thread>

#include "clock.hpp"

namespace wz {
namespace {

struct Handle {
  HANDLE value;
  ~Handle() {
    if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
  }
};

std::wstring wide(std::string_view text) {
  if (text.empty()) return {};
  const auto size = static_cast<int>(text.size());
  const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0);
  if (!length) throw std::runtime_error("invalid UTF-8 in process arguments");
  std::wstring out(static_cast<std::size_t>(length), L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, out.data(), length);
  return out;
}

std::wstring quote(std::wstring_view arg) {
  std::wstring out = L"\"";
  std::size_t slashes = 0;
  for (wchar_t c : arg) {
    if (c == L'\\') {
      ++slashes;
      continue;
    }
    out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
    out += c;
    slashes = 0;
  }
  out.append(slashes * 2, L'\\');
  return out + L'"';
}

double seconds(FILETIME time) {
  ULARGE_INTEGER ticks{};
  ticks.LowPart = time.dwLowDateTime;
  ticks.HighPart = time.dwHighDateTime;
  return static_cast<double>(ticks.QuadPart) / 1e7;
}

// Samples on its own thread, so that a slow sample never delays noticing the target's exit.
class Sampler {
 public:
  Sampler(JobObserver& observer, int64_t t0, int64_t interval_ns)
      : thread_([this, &observer, t0, interval_ns] {
          std::unique_lock lock(mutex_);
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
  auto executable = std::filesystem::path(wide(args.command.front()));
  if (executable.is_relative() && executable.has_parent_path())
    executable = std::filesystem::path(cwd) / executable;
  std::wstring command = quote(executable.native());
  for (std::size_t i = 1; i < args.command.size(); ++i) command += L" " + quote(wide(args.command[i]));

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

  STARTUPINFOEXW startup{};
  startup.StartupInfo.cb = sizeof(startup);
  startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
  startup.StartupInfo.hStdInput = input.value;
  startup.StartupInfo.hStdOutput = output.value;
  startup.StartupInfo.hStdError = error.value;
  startup.lpAttributeList = attributes;
  PROCESS_INFORMATION child{};
  if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE,
                      EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED | CREATE_NEW_PROCESS_GROUP, nullptr, cwd.c_str(),
                      &startup.StartupInfo, &child))
    return fail(GetLastError());
  Handle process{child.hProcess};
  Handle thread{child.hThread};
  if (!AssignProcessToJobObject(job.value, process.value)) {
    const auto code = GetLastError();
    TerminateProcess(process.value, 127);
    WaitForSingleObject(process.value, INFINITE);
    return fail(code);
  }
  // Destroyed before the job: the profiler has to let go of every thread first.
  std::optional<JobObserver> observer;
  std::optional<ThreadProfiler> profiler;
  if (observe) {
    observer.emplace(job.value, child.dwProcessId, *observe);
    if (!observe->collector_on || observe->collector_on("profile")) profiler.emplace(job.value);
  }
  out.started_ns = mono_ns();
  if (ResumeThread(thread.value) == static_cast<DWORD>(-1)) return fail(GetLastError());
  std::optional<Sampler> sampler;
  if (observer) sampler.emplace(*observer, out.started_ns, observe->interval_ns);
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
  if (profiler) profiler->finish(out.out, observe->max_nodes);
  if (observer) observer->finish(out);
  DWORD code = 0;
  if (!GetExitCodeProcess(process.value, &code)) return fail(GetLastError());
  out.exit_code = static_cast<int>(std::bit_cast<std::int32_t>(code));
  if (out.status == "ok" && code != 0) out.status = "failed";
  return out;
}

}  // namespace wz
