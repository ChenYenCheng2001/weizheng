// peakmem PROGRAM [ARGS...]: runs a program and prints its peak working set, for the control arm of round 14 (Windows).
// hyperfine has no memory metric on Windows; this gives its agents one that cannot hang on a program that is not found.
// The program is killed with peakmem (a job object), so that nothing outlives a tool call that was cut off.
#include <windows.h>
#include <psapi.h>

#include <cstdio>
#include <string>

static std::wstring quoted(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : a) {
        if (c == L'\\') { ++slashes; continue; }
        out.append(c == L'"' ? 2 * slashes + 1 : slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(2 * slashes, L'\\');
    return out + L'"';
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: peakmem PROGRAM [ARGS...]\n");
        return 2;
    }
    std::wstring line;
    for (int i = 1; i < argc; ++i) line += (i > 1 ? L" " : L"") + quoted(argv[i]);

    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit)) {
        std::fprintf(stderr, "peakmem: no job object (error %lu)\n", GetLastError());
        return 2;
    }
    STARTUPINFOW start{};
    start.cb = sizeof start;
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &start, &process)) {
        std::fprintf(stderr, "peakmem: cannot run %ls (error %lu)\n", argv[1], GetLastError());
        return 127;
    }
    if (!AssignProcessToJobObject(job, process.hProcess)) {
        std::fprintf(stderr, "peakmem: no job for the program (error %lu)\n", GetLastError());
        TerminateProcess(process.hProcess, 2);
        return 2;
    }
    ResumeThread(process.hThread);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(process.hProcess, &code);
    PROCESS_MEMORY_COUNTERS memory{};
    if (!GetProcessMemoryInfo(process.hProcess, &memory, sizeof memory)) {
        std::fprintf(stderr, "peakmem: no memory figure (error %lu)\n", GetLastError());
        return 2;
    }
    std::fprintf(stderr, "peak memory %.1f MiB, exit code %lu\n", memory.PeakWorkingSetSize / 1048576.0, code);
    return static_cast<int>(code);
}
