#!/usr/bin/env python3
"""Run one command in a Windows job object: a memory limit for the whole tree, a timeout, and nothing left afterwards.

  jobrun.py MEMORY_MB TIMEOUT_S REPORT -- COMMAND...     exit code of the command; 124 on timeout
Each process may use half of MEMORY_MB, so that one program that grows without end fails alone and does not take the agent with it.
REPORT gets one line: peak_mb, processes still alive 3 s after the command ended (they are stopped) with their names, timed_out.
Written after the pilot of round 16, in which a program an agent had built used 8 GB, and stopping the harness left the tree running.
The job is closed, and so stopped, when this process dies for any reason. Standard library only."""
import ctypes
import shutil
import subprocess
import sys
import time
from ctypes import wintypes as w

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
for name, res, args in (
        ("CreateJobObjectW", w.HANDLE, [w.LPVOID, w.LPCWSTR]),
        ("SetInformationJobObject", w.BOOL, [w.HANDLE, ctypes.c_int, w.LPVOID, w.DWORD]),
        ("QueryInformationJobObject", w.BOOL, [w.HANDLE, ctypes.c_int, w.LPVOID, w.DWORD, w.LPVOID]),
        ("AssignProcessToJobObject", w.BOOL, [w.HANDLE, w.HANDLE]),
        ("OpenProcess", w.HANDLE, [w.DWORD, w.BOOL, w.DWORD]),
        ("QueryFullProcessImageNameW", w.BOOL, [w.HANDLE, w.DWORD, w.LPWSTR, w.LPVOID]),
        ("CloseHandle", w.BOOL, [w.HANDLE]),
        ("TerminateJobObject", w.BOOL, [w.HANDLE, w.UINT])):
    f = getattr(k32, name)
    f.restype, f.argtypes = res, args
ntdll = ctypes.WinDLL("ntdll")
ntdll.NtResumeProcess.argtypes = [w.HANDLE]


class Basic(ctypes.Structure):
    _fields_ = [("PerProcessUserTimeLimit", ctypes.c_int64), ("PerJobUserTimeLimit", ctypes.c_int64), ("LimitFlags", w.DWORD),
                ("MinimumWorkingSetSize", ctypes.c_size_t), ("MaximumWorkingSetSize", ctypes.c_size_t), ("ActiveProcessLimit", w.DWORD),
                ("Affinity", ctypes.c_size_t), ("PriorityClass", w.DWORD), ("SchedulingClass", w.DWORD)]


class Extended(ctypes.Structure):
    _fields_ = [("Basic", Basic), ("IoInfo", ctypes.c_uint64 * 6), ("ProcessMemoryLimit", ctypes.c_size_t), ("JobMemoryLimit", ctypes.c_size_t),
                ("PeakProcessMemoryUsed", ctypes.c_size_t), ("PeakJobMemoryUsed", ctypes.c_size_t)]


class Accounting(ctypes.Structure):
    _fields_ = [("times", ctypes.c_int64 * 4), ("TotalPageFaultCount", w.DWORD), ("TotalProcesses", w.DWORD),
                ("ActiveProcesses", w.DWORD), ("TotalTerminatedProcesses", w.DWORD)]


def names(job):
    """programs of the processes in the job"""
    class Ids(ctypes.Structure):
        _fields_ = [("assigned", w.DWORD), ("listed", w.DWORD), ("ids", ctypes.c_size_t * 256)]
    ids, out = Ids(), []
    k32.QueryInformationJobObject(job, 3, ctypes.byref(ids), ctypes.sizeof(ids), None)
    for pid in ids.ids[:ids.listed]:
        h = k32.OpenProcess(0x1000, False, pid)
        if h:
            buf, size = ctypes.create_unicode_buffer(1024), w.DWORD(1024)
            if k32.QueryFullProcessImageNameW(h, 0, buf, ctypes.byref(size)):
                out.append(buf.value.replace("/", "\\").split("\\")[-1].replace(" ", "_"))
            k32.CloseHandle(h)
    return out


def check(ok, what):
    if not ok:
        raise OSError(f"{what}: error {ctypes.get_last_error()}")


def main():
    memory, timeout, report = float(sys.argv[1]), float(sys.argv[2]), sys.argv[3]
    assert sys.argv[4] == "--"
    command = sys.argv[5:]
    command[0] = shutil.which(command[0]) or command[0]
    job = k32.CreateJobObjectW(None, None)
    check(job, "CreateJobObject")
    limit = Extended()
    limit.Basic.LimitFlags = 0x2000 | 0x200 | 0x100  # kill on close, job memory, process memory
    limit.JobMemoryLimit = int(memory * 1024 * 1024)
    limit.ProcessMemoryLimit = limit.JobMemoryLimit // 2
    check(k32.SetInformationJobObject(job, 9, ctypes.byref(limit), ctypes.sizeof(limit)), "SetInformationJobObject")
    p = subprocess.Popen(command, stdin=subprocess.DEVNULL, creationflags=0x4)  # suspended, so that no child escapes the job
    check(k32.AssignProcessToJobObject(job, int(p._handle)), "AssignProcessToJobObject")
    ntdll.NtResumeProcess(int(p._handle))
    timed_out = False
    try:
        code = p.wait(timeout)
    except subprocess.TimeoutExpired:
        timed_out, code = True, 124
    acc, peak = Accounting(), Extended()
    end = time.monotonic() + (0 if timed_out else 3)
    while True:  # programs that are just ending do not count as left behind
        k32.QueryInformationJobObject(job, 1, ctypes.byref(acc), ctypes.sizeof(acc), None)
        if not acc.ActiveProcesses or time.monotonic() >= end:
            break
        time.sleep(0.1)
    left = names(job) if acc.ActiveProcesses else []
    k32.QueryInformationJobObject(job, 9, ctypes.byref(peak), ctypes.sizeof(peak), None)
    k32.TerminateJobObject(job, 1)
    with open(report, "w") as f:
        f.write(f"peak_mb {peak.PeakJobMemoryUsed / 1048576:.0f} alive {acc.ActiveProcesses} timed_out {int(timed_out)}{" left " + "+".join(left) if left else ""}\n")
    sys.exit(code if 0 <= code < 256 else 1)


main()
