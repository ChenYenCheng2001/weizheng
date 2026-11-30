#!/usr/bin/env python3
"""Does observing a program change its wall time?

  sampler_effect.py WZ [N]     WZ is a wz program, N runs per program and way (default 12). Needs g++.
The same programs run under a plain timer (process creation to exit, output discarded) and under wz with different
collectors, in random order: one run at a time, and --repeat 3, whose mean is one value. Prints the median, the lowest and
the highest wall time."""
import os
import random
import re
import subprocess
import sys
import tempfile
import time
from statistics import median

here = os.path.dirname(os.path.abspath(__file__))
wz, n = os.path.abspath(sys.argv[1]), int(sys.argv[2]) if len(sys.argv) > 2 else 12
tmp = tempfile.mkdtemp()
tasks = os.path.join(here, "agent", "tasks")
mm = open(os.path.join(tasks, "matmul", "mm.cpp"), encoding="utf-8").read()
head, tail = mm.index("  for (int i = 0; i < n; ++i)"), mm.index("int main")
fast = mm[:head] + """  for (int i = 0; i < n; ++i)
    for (int k = 0; k < n; ++k) {
      const float x = a[i * n + k];
      for (int j = 0; j < n; ++j) c[i * n + j] += x * b[k * n + j];
    }
}

""" + mm[tail:]
open(os.path.join(tmp, "fast.cpp"), "w", encoding="utf-8").write(fast)
sources = {"matmul": os.path.join(tasks, "matmul", "mm.cpp"), "matmul, loops swapped": os.path.join(tmp, "fast.cpp"),
           "hotspot": os.path.join(tasks, "hotspot", "scan.cpp")}
programs = {}
for name, src in sources.items():
    programs[name] = os.path.join(tmp, re.sub(r"\W+", "_", name) + ".exe")
    subprocess.run(["g++", "-O2", "-o", programs[name], src], check=True)
WALL = re.compile(r"wall ([\d.]+) (s|ms)")


def plain(exe):
    t = time.perf_counter()
    subprocess.run([exe], stdout=subprocess.DEVNULL, check=True)
    return time.perf_counter() - t


def under_wz(*options):
    def run(exe):
        r = subprocess.run([wz, "run", "--db", os.path.join(tmp, "db"), *options, "--", exe], capture_output=True, text=True,
                           encoding="utf-8", cwd=tmp, check=True)
        m = WALL.search(r.stdout)
        return float(m[1]) * (1 if m[2] == "s" else 1e-3)
    return run


ways = {"plain timer": plain, "time and memory only": under_wz("--only", "cpu,memory"),
        "all but hot functions": under_wz("--only", "cpu,memory,os,io,network,gpu,energy"),
        "time, memory, hot functions": under_wz("--only", "cpu,memory,profile"), "default": under_wz(),
        "default, --repeat 3": under_wz("--repeat", "3")}
random.seed(10)
got = {}
for _ in range(n):
    for name, exe in random.sample(list(programs.items()), len(programs)):
        for way in random.sample(list(ways), len(ways)):
            time.sleep(0.3)
            got.setdefault((name, way), []).append(ways[way](exe))
print(subprocess.run([wz, "--version"], capture_output=True, text=True).stdout.strip(), f"n = {n}")
for name in programs:
    base = median(got[name, "plain timer"])
    for way in ways:
        v = got[name, way]
        print(f"{name:24}{way:30}{median(v):7.3f} s {median(v) / base - 1:+7.1%}   {min(v):.3f} to {max(v):.3f}")
