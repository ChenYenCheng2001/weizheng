// Reference launcher, independent of wz: starts a command, waits, prints wall (QPC), CPU and peak working set as JSON.
// Its wall runs from just before CreateProcess to the end of the process, so it includes process creation and teardown.
//   ref COMMAND ARGS...        (stdout and stderr of the command are discarded)
#include <windows.h>
#include <psapi.h>

#include <cstdio>
#include <string>

static std::wstring quote(const wchar_t* a) {  // CommandLineToArgvW rules
  std::wstring s = a, r = L"\"";
  size_t back = 0;
  for (wchar_t c : s) {
    if (c == L'\\') { ++back; continue; }
    if (c == L'"') { r.append(back * 2 + 1, L'\\'); back = 0; r += c; continue; }
    r.append(back, L'\\');
    back = 0;
    r += c;
  }
  r.append(back * 2, L'\\');
  return r + L"\"";
}

int wmain(int argc, wchar_t** argv) {
  std::wstring cmd;
  for (int i = 1; i < argc; ++i) cmd += (i > 1 ? L" " : L"") + quote(argv[i]);
  SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
  HANDLE null = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
  STARTUPINFOW si{sizeof si};
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdInput = si.hStdOutput = si.hStdError = null;
  PROCESS_INFORMATION pi{};
  LARGE_INTEGER f, a, b;
  QueryPerformanceFrequency(&f);
  QueryPerformanceCounter(&a);
  if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) return 2;
  WaitForSingleObject(pi.hProcess, INFINITE);
  QueryPerformanceCounter(&b);
  DWORD code = 0;
  GetExitCodeProcess(pi.hProcess, &code);
  FILETIME c, e, k, u;
  GetProcessTimes(pi.hProcess, &c, &e, &k, &u);
  PROCESS_MEMORY_COUNTERS m{};
  m.cb = sizeof m;
  GetProcessMemoryInfo(pi.hProcess, &m, sizeof m);
  auto sec = [](FILETIME t) { return static_cast<double>((static_cast<unsigned long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime) / 1e7; };
  std::printf("{\"wall\": %.6f, \"cpu\": %.6f, \"peak\": %llu, \"exit\": %lu}\n",
              static_cast<double>(b.QuadPart - a.QuadPart) / static_cast<double>(f.QuadPart), sec(k) + sec(u),
              static_cast<unsigned long long>(m.PeakWorkingSetSize), code);
  return 0;
}
