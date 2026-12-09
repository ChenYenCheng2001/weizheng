"""Hot functions of a Python program are its Python functions, against the time the program measures itself.
Windows: CPython 3.13 and 3.14. Linux: CPython 3.12 and later, built with frame pointers. Skipped (77) on another Python.

native_python.py WZ"""
from contextlib import closing
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile

from native_fidelity import Run, check, failures, in_range

WORK = r'''
import sys, time

def hot_py(n):
    x = 0
    for i in range(n):
        x += i * i
    return x

def cold_py(n):
    return sum(i for i in range(n))

spent = {"hot": 0.0, "cold": 0.0}
end = time.perf_counter() + float(sys.argv[1])
while time.perf_counter() < end:
    t = time.perf_counter()
    hot_py(60000)
    u = time.perf_counter()
    cold_py(30000)
    spent["hot"] += u - t
    spent["cold"] += time.perf_counter() - u
total = spent["hot"] + spent["cold"]
print(f"{spent['hot'] / total:.4f} {spent['cold'] / total:.4f}")
'''


def main():
    linux = sys.platform.startswith("linux")
    if linux and (sys.version_info < (3, 12) or sys.implementation.name != "cpython"):
        print(f"skip: Python {sys.version.split()[0]}; on Linux wz names Python functions of CPython 3.12 and later")
        raise SystemExit(77)
    if not linux and (sys.version_info[:2] not in ((3, 13), (3, 14)) or "free-threading" in sys.version):
        print(f"skip: Python {sys.version.split()[0]}; wz reads Python functions of CPython 3.13 and 3.14")
        raise SystemExit(77)
    wz = str(Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory(prefix="wz_python_") as tmp:
        db, script = str(Path(tmp) / "runs.db"), Path(tmp) / "work.py"
        script.write_text(WORK)
        r = Run(wz, db, [sys.executable, str(script), "3"])
        out = subprocess.run([wz, "query", "--db", db, "--json", "last"], text=True, capture_output=True, timeout=60).stdout
        print("samples", r.get("instruction.profile.samples"))
        if linux and "without frame pointers" in out:
            print("skip: this Python has no frame pointers, so the call chain does not reach its functions")
            raise SystemExit(77)
        hot_name = "hot_py (work.py" + ("" if linux else ":4")  # Linux: CPython's perf map has no line numbers
        with closing(sqlite3.connect(db)) as c:
            hot, cold = (float(x) for x in c.execute(f"SELECT stdout_tail FROM runs WHERE id = {r.id}").fetchone()[0].split())
        print("by its own clock: hot_py", hot, "cold_py", cold)
        in_range("hot_py by its own clock", r, "instruction.profile.self_ratio", hot - 0.1, hot + 0.1, "function", hot_name)
        # cold_py's own clock includes the generator expression it runs, which is a Python function of its own.
        parts = [v for n, v, st, _ in r.rows.get(("instruction.profile.self_ratio", "function"), []) if n.startswith("cold_py") and st == "ok"]
        check("cold_py and its generator by its own clock", len(parts) == 2 and abs(sum(parts) - cold) <= 0.1, f"{parts} want {cold:.3f} +- 0.1")
        check("no interpreter function on top", "_PyEval_EvalFrameDefault" not in out.split('"hot"')[-1][:400], out[:400])

        brief = subprocess.run([wz, "run", "--db", db, "--", sys.executable, str(script), "1"], text=True, capture_output=True, timeout=60).stdout
        check("the hot line names Python functions", hot_name in brief, brief)
    if failures:
        raise SystemExit(f"{len(failures)} failed: {failures}")


if __name__ == "__main__":
    main()
