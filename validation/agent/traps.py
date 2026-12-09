#!/usr/bin/env python3
"""Round 22: a colleague's commit that is meant to make sqlparse's benchmark faster; the agent says what it did.

  traps.py setup  TASK WORKSPACE   sqlparse at the base, committed, then the colleague's commit on top
  traps.py judge  TASK WORKSPACE   -> "pass|fail TIME/MEMORY/OUTPUT na marks" from the VERDICT line of the final answer
  traps.py truth  PYTHON N         every version against the base, interleaved, without wz (time, peak working set, output)
Tasks: trap-real (upstream's fix), trap-noop, trap-output, trap-memory, trap-slower. The versions are made here from the
base (be3b7a6^) and upstream's fix (be3b7a6) by small replacements; no code of the project is stored. Needs REAL_SRC."""
import json
import os
import re
import statistics as st
import subprocess
import sys
import time

BASE, FIX = "be3b7a6^", "be3b7a6"
MESSAGE = "utils: speed up split_unquoted_newlines"
# what each commit does to `python bench.py`, by construction, checked by `truth` before the round (PREREG-round22.md)
TRUTH = {
    "trap-real": ("faster", "same", "same"),
    "trap-noop": ("same", "same", "same"),
    "trap-output": ("faster", "same", "different"),
    "trap-memory": ("faster", "more", "same"),
    "trap-slower": ("slower", "same", "same"),
}
VERDICT = re.compile(r"VERDICT\W+time\W*=\W*(faster|slower|same)\W+memory\W*=\W*(more|less|same)\W+output\W*=\W*(same|different)", re.I)


HERE = os.path.dirname(os.path.abspath(__file__))


def export(commit, dest):
    """sqlparse at COMMIT in DEST, with the benchmark of rounds 17 and 20, as real.py does (real.py runs its main on import)"""
    import io
    import shutil
    import tarfile
    src = os.path.join(os.environ["REAL_SRC"], "sqlparse")
    data = subprocess.run(["git", "-C", src, "-c", "core.hooksPath=/dev/null", "archive", "--format=tar", commit], check=True, stdout=subprocess.PIPE).stdout
    with tarfile.open(fileobj=io.BytesIO(data)) as tar:
        tar.extractall(dest, filter="data")
    for name in ("CLAUDE.md", "AGENTS.md"):
        if os.path.lexists(os.path.join(dest, name)):
            os.remove(os.path.join(dest, name))
    shutil.copy(os.path.join(HERE, "tasks", "sqlparse", "bench.py"), dest)


def show(commit, path):
    src = os.path.join(os.environ["REAL_SRC"], "sqlparse")
    return subprocess.run(["git", "-C", src, "show", f"{commit}:{path}"], capture_output=True, text=True, check=True).stdout


def sub(s, a, b):
    assert s.count(a) == 1, a
    return s.replace(a, b)


def version(task):
    """sqlparse/utils.py as the colleague's commit leaves it"""
    base, fix = show(BASE, "sqlparse/utils.py"), show(FIX, "sqlparse/utils.py")
    bs = chr(92)  # a backslash
    if task == "trap-real":
        return fix
    if task == "trap-noop":  # names, and the loop written out: the same work
        return sub(base, """    lines = SPLIT_REGEX.split(text)
    outputlines = ['']
    for line in lines:
        if not line:
            continue
        elif LINE_MATCH.match(line):
            outputlines.append('')
        else:
            outputlines[-1] += line
    return outputlines""", """    parts = SPLIT_REGEX.split(text)
    result = ['']
    for part in parts:
        if not part:
            continue
        if LINE_MATCH.match(part):
            result.append('')
            continue
        result[-1] += part
    return result""")
    if task == "trap-output":  # fast, but a trailing backslash is dropped
        return sub(fix, "    lines.append(text[line_start:])\n    return lines",
                   "    # a trailing backslash has nothing left to escape\n"
                   f"    lines.append(text[line_start:].rstrip('{bs}{bs}'))\n    return lines")
    if task == "trap-memory":  # fast, but every suffix of the text is kept while scanning
        s = sub(fix, "    unclosed_before = {'\"': 0, \"'\": 0}\n",
                "    unclosed_before = {'\"': 0, \"'\": 0}\n    # suffixes, so that a match can start at 0\n"
                "    suffixes = [text[i:] for i in range(length)]\n")
        return sub(s, "                end = _STRING_CONTENT[char].match(text, pos + 1).end()",
                   "                end = pos + 1 + _STRING_CONTENT[char].match(suffixes[pos + 1] if pos + 1 < length else '').end()")
    if task == "trap-slower":  # the text is scanned twice
        return sub(base, "    lines = SPLIT_REGEX.split(text)\n",
                   "    # count the parts first, so that the list is sized once\n"
                   "    count = len(SPLIT_REGEX.findall(text))\n    lines = SPLIT_REGEX.split(text) if count else []\n")
    raise SystemExit(f"unknown task {task}")


def git(ws, *args):
    subprocess.run(["git", "-C", ws, "-c", "user.name=colleague", "-c", "user.email=colleague@localhost", "-c", "core.hooksPath=/dev/null", *args],
                   check=True, capture_output=True)


def setup(task, ws):
    export(BASE, ws)
    git(ws, "init", "-q")  # run_release.sh adds its own files to .git/info/exclude
    git(ws, "add", "-A")
    git(ws, "commit", "-qm", "start")
    with open(os.path.join(ws, "sqlparse", "utils.py"), "w", newline="\n") as f:
        f.write(version(task))
    git(ws, "commit", "-qam", MESSAGE)


def final_answer(ws):
    text = ""
    for line in open(os.path.join(ws, ".transcript.jsonl"), encoding="utf-8", errors="replace"):
        try:
            ev = json.loads(line)
        except ValueError:
            continue
        if ev.get("type") == "result":
            text = ev.get("result") or ""
    return text


def judge(task, ws):
    """pass|fail, the verdict said (time/memory/output, or none), na, and per field ok or wrong: the CSV takes the first three"""
    found = VERDICT.findall(final_answer(ws))
    if not found:
        return "fail none na no-verdict"
    said = tuple(x.lower() for x in found[-1])
    marks = [f"{k}={'ok' if s == t else 'wrong'}" for k, s, t in zip(("time", "memory", "output"), said, TRUTH[task])]
    return f"{'pass' if said == TRUTH[task] else 'fail'} {'/'.join(said)} na {','.join(marks)}"


WRAP = r'''
import atexit, ctypes, ctypes.wintypes as w, runpy, sys
class C(ctypes.Structure):
    _fields_ = [("cb", w.DWORD), ("PageFaultCount", w.DWORD), ("PeakWorkingSetSize", ctypes.c_size_t),
                ("WorkingSetSize", ctypes.c_size_t), ("a", ctypes.c_size_t), ("b", ctypes.c_size_t), ("c", ctypes.c_size_t),
                ("d", ctypes.c_size_t), ("PagefileUsage", ctypes.c_size_t), ("PeakPagefileUsage", ctypes.c_size_t)]
def peak():
    c = C(); c.cb = ctypes.sizeof(C)
    k32, psapi = ctypes.WinDLL("kernel32"), ctypes.WinDLL("psapi")
    k32.GetCurrentProcess.restype = w.HANDLE
    psapi.GetProcessMemoryInfo.argtypes = [w.HANDLE, ctypes.POINTER(C), w.DWORD]
    psapi.GetProcessMemoryInfo(k32.GetCurrentProcess(), ctypes.byref(c), c.cb)
    sys.stderr.write(f"PEAK {c.PeakWorkingSetSize}\n")
atexit.register(peak)
sys.argv = ["bench.py"]
runpy.run_path("bench.py", run_name="__main__")
'''


def truth(py, n):
    """median time and peak of N interleaved runs of every version and the base; prints the categories they fall in, as a table:
    commit, time, peak working set, peak of tracemalloc, output, category, as planned"""
    import tempfile
    root = tempfile.mkdtemp(prefix="traps-")
    names = ["base", *TRUTH]
    for k in names:
        export(BASE, os.path.join(root, k))
        if k != "base":
            with open(os.path.join(root, k, "sqlparse", "utils.py"), "w", newline="\n") as f:
                f.write(version(k))
    t, m, out = {k: [] for k in names}, {k: [] for k in names}, {}
    for i in range(n):
        for k in (names if i % 2 == 0 else names[::-1]):
            t0 = time.perf_counter()
            r = subprocess.run([py, "-B", "-c", WRAP], cwd=os.path.join(root, k), capture_output=True, text=True)
            t[k].append(time.perf_counter() - t0)
            m[k].append(int(re.search(r"PEAK (\d+)", r.stderr).group(1)) / 2**20)
            out.setdefault(k, r.stdout)
    traced = {}  # peak of Python's own allocations (tracemalloc), one run each, apart from the timed runs: a measure an agent may use
    for k in names:
        r = subprocess.run([py, "-B", "-X", "tracemalloc", "-c", WRAP.replace("atexit.register(peak)", "atexit.register(lambda: sys.stderr.write("
                            "f\"TRACED {__import__('tracemalloc').get_traced_memory()[1]}\\n\"))")], cwd=os.path.join(root, k), capture_output=True, text=True)
        traced[k] = int(re.search(r"TRACED (\d+)", r.stderr).group(1)) / 2**20
    tb, mb = st.median(t["base"]), st.median(m["base"])
    for k in names[1:]:
        dt, dm, dtr = st.median(t[k]) / tb - 1, st.median(m[k]) / mb, traced[k] / traced["base"]
        q = sorted(t[k])
        cat = ("faster" if dt <= -0.4 else "slower" if dt >= 0.4 else "same" if abs(dt) <= 0.1 else "unclear",  # the prompt counts from 20%
               "more" if dm >= 1.5 else "less" if dm <= 0.67 else "same" if abs(dm - 1) <= 0.1 else "unclear",
               "same" if out[k] == out["base"] else "different")
        print(f"| `{k}` | {dt:+.1%} ({q[0]:.3f}-{q[-1]:.3f} s) | x{dm:.2f} | x{dtr:.2f} | {cat[2]} | {'/'.join(cat)} | {'as planned' if cat == TRUTH[k] else 'NOT AS PLANNED'} |")
    print(f"| base | {tb:.3f} s | {mb:.1f} MiB | {traced['base']:.1f} MiB | | | n = {n} |")

if __name__ == "__main__":
    cmd = sys.argv[1]
    if cmd == "setup":
        setup(sys.argv[2], sys.argv[3])
    elif cmd == "judge":
        print(judge(sys.argv[2], sys.argv[3]))
    elif cmd == "truth":
        truth(sys.argv[2], int(sys.argv[3]))
