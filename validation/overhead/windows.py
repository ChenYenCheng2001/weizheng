"""Overhead of wz against no wz. Fixed before the first run: 60 blocks, random order within a block, every block holds every arm once; the program tells the
time of its own work (no process start in it); statistic = median over blocks of (arm / plain of the same block), 95% interval by bootstrap
over blocks (10,000 draws, seed 1). All values are kept in a CSV. Two programs: a Python loop and a native loop, both with little memory.

windows.py OLD_WZ NEW_WZ PYTHON NATIVE_EXE [CSV]   (NATIVE_EXE: loop.cpp built with g++ -O2 -static). Results: windows-2026-12-02.csv
Runs on Linux too; CSV defaults to windows-new.csv."""
import csv
import random
import re
import statistics as s
import subprocess
import sys

old, new, py, native = sys.argv[1:5]
out = sys.argv[5] if len(sys.argv) > 5 else "windows-new.csv"
loop = "import time\nt=time.perf_counter()\nx=0\nfor i in range(9000000): x+=i*i\nprint('T', time.perf_counter()-t)"
programs = {"python": [py, "-I", "-c", loop], "native": [native]}
wz = {"old default": (old, ()), "old cpu,memory": (old, ("--only", "cpu,memory")), "new default": (new, ()), "new cpu,memory": (new, ("--only", "cpu,memory"))}
random.seed(1)
rows = []
for block in range(60):
    for prog, cmd in programs.items():
        for arm in random.sample(["plain", *wz], 5):
            full = cmd if arm == "plain" else [wz[arm][0], "run", "--db", "ov2.db", *wz[arm][1], "--", *cmd]
            p = subprocess.run(full, capture_output=True, text=True)
            m = re.search(r"\bT ([\d.]+)", p.stdout + p.stderr)
            if not m:
                sys.exit(f"no time: {arm} {prog}\n{p.stdout}\n{p.stderr}")
            rows.append((block, prog, arm, float(m.group(1))))
with open(out, "w", newline="") as f:
    csv.writer(f).writerows([("block", "program", "arm", "seconds"), *rows])
t = {(b, p, a): v for b, p, a, v in rows}
for prog in programs:
    print(prog, "plain median", round(s.median(t[b, prog, "plain"] for b in range(60)), 4), "s")
    for arm in wz:
        r = [t[b, prog, arm] / t[b, prog, "plain"] for b in range(60)]
        rng = random.Random(1)
        boot = sorted(s.median(rng.choices(r, k=60)) for _ in range(10000))
        print(f"  {arm:16} {s.median(r) - 1:+.2%}  [{boot[250] - 1:+.2%}, {boot[9749] - 1:+.2%}]")
    r = [t[b, prog, "new default"] / t[b, prog, "old default"] for b in range(60)]
    rng = random.Random(1)
    boot = sorted(s.median(rng.choices(r, k=60)) for _ in range(10000))
    print(f"  new default against old default {s.median(r) - 1:+.2%}  [{boot[250] - 1:+.2%}, {boot[9749] - 1:+.2%}]")
