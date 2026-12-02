#!/usr/bin/env python3
"""Analysis of round 13, written before any run (PREREG-round13.md). Standard library only.

  round13.py RESULTS.csv WORK_DIR [N]     N = runs per cell planned (default 20); refuses an incomplete round
Two arms: hf3 (hyperfine, the best rules wz's side could write: 3 runs, memory and output recipes) and wz040 (the candidate).
Round 12's hf arm ran 10 times per benchmark by hyperfine's default, which is part of its extra wall time; hf3 removes that
handicap. Round 12's tests against no wz are not touched by this round; nothing of it is pooled.
Two-sided permutation tests on the difference of the means, 200,000 random arrangements, seed fixed."""
import csv
import os
import random
import subprocess
import sys
from math import comb
from statistics import mean

here = os.path.dirname(os.path.abspath(__file__))
DRAWS = 200_000


# copied unchanged from round12.py, which runs when it is imported
def permutation(a, b):
    r = random.Random(12)
    z, n, total = a + b, len(a), sum(a) + sum(b)
    seen, hit = abs(mean(a) - mean(b)), 0
    for _ in range(DRAWS):
        s = sum(r.sample(z, n))
        hit += abs(s / n - (total - s) / len(b)) >= seen - 1e-9 * max(1, seen)
    return (hit + 1) / (DRAWS + 1)


def ratio_interval(a, b, draws=10000):
    """95% bootstrap interval of mean(b) / mean(a) - 1."""
    r = random.Random(10)
    x = sorted(mean(r.choices(b, k=len(b))) / mean(r.choices(a, k=len(a))) - 1 for _ in range(draws))
    return x[int(0.025 * draws)], x[int(0.975 * draws) - 1]


def script(name, *args):
    return subprocess.run([sys.executable, os.path.join(here, name), *args], capture_output=True, text=True, encoding="utf-8", check=True)


TASKS, PRIMARY = ("matmul", "hotspot"), ("context", "api_requests", "duration_s")
ARMS = ("hf3", "wz040")
SECONDARY = ("speedup", "rss_ratio", "tool_calls", "cost_usd", "output_tokens")


def fisher(a, n, b, m):
    k, total = a + b, n + m
    p = lambda i: comb(n, i) * comb(m, k - i) / comb(total, k)
    seen = p(a)
    return min(1.0, sum(p(i) for i in range(max(0, k - m), min(n, k) + 1) if p(i) <= seen * (1 + 1e-9)))


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    path, work = sys.argv[1], sys.argv[2]
    rows, n = list(csv.DictReader(open(path))), int(sys.argv[3]) if len(sys.argv) > 3 else 20
    for r in rows:
        r["context"] = sum(float(r[k]) for k in ("input_tokens", "cache_read", "cache_write"))

    def cell(task, arm, metric):
        return [float(r[metric]) for r in rows if r["task"] == task and r["arm"] == arm]

    sizes = {(t, a): len(cell(t, a, "context")) for t in TASKS for a in ARMS}
    print("runs", sizes)
    if any(v != n for v in sizes.values()):
        sys.exit("incomplete: no outcome is looked at")

    print("\nwz040 against hyperfine with tuned rules (what the public text may say)")
    tests = sorted((permutation(cell(t, "hf3", m), cell(t, "wz040", m)), t, m) for t in TASKS for m in PRIMARY)
    held, so_far = {}, 0
    for i, (p, t, m) in enumerate(tests):
        so_far = max(so_far, min(1, p * (len(tests) - i)))
        a, b = cell(t, "hf3", m), cell(t, "wz040", m)
        held[t, m] = so_far < 0.05 and mean(b) < mean(a)
        lo, hi = ratio_interval(a, b)
        print(f"  {t:8}{m:13}{mean(a):11.1f} -> {mean(b):11.1f} {mean(b) / mean(a) - 1:+7.1%}  [{lo:+.1%}, {hi:+.1%}]  p {p:.5f}  Holm {so_far:.5f}"
              f"  {'holds' if held[t, m] else '-'}")

    print("\nsecondary (uncorrected)")
    for t in TASKS:
        for m in SECONDARY:
            x, y = cell(t, "hf3", m), cell(t, "wz040", m)
            print(f"  {t:8}{m:14} hf3 {mean(x):.4g}  wz040 {mean(y):.4g} (p {permutation(x, y):.3f})")
        print(f"  {t:8}passed the judge " + "  ".join(f"{a} {sum(r['pass'] == 'pass' for r in rows if r['task'] == t and r['arm'] == a)}/{n}" for a in ARMS))
    for limit in (11, 13):
        a, b = (sum(x >= limit for x in cell("matmul", arm, "speedup")) for arm in ARMS)
        print(f"  matmul runs with a speedup of {limit} or more: hf3 {a}/{n}  wz040 {b}/{n} (Fisher p {fisher(a, n, b, n):.3f})")

    quality = list(csv.DictReader(script("report_quality.py", path).stdout.splitlines()))
    agree = {(t, a): sum(int(r["speedup_correct"]) for r in quality if r["task"] == t and r["arm"] == a) for t in TASKS for a in ARMS}
    hidden = list(csv.DictReader(script("hidden.py", path, work).stdout.splitlines()))
    right = {(t, a): sum(r["right"] == r["inputs"] for r in hidden if r["task"] == t and r["arm"] == a) for t in TASKS for a in ARMS}
    print("\nstated speedup within 30% of the judge, and right on every hidden input")
    for t in TASKS:
        print(f"  {t:8}speedup " + "  ".join(f"{a} {agree[t, a]}/{n}" for a in ARMS) + "   hidden " + "  ".join(f"{a} {right[t, a]}/{n}" for a in ARMS))
    print("\nbehaviour (behaviour.py)")
    print(script("behaviour.py", path).stdout)
    print("positioning: the public text may say wz needs less than hyperfine with tuned rules for", [k for k, ok in held.items() if ok] or "nothing")


main()
