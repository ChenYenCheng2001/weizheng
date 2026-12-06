#!/usr/bin/env python3
"""Analysis of round 11, written before any run (PREREG-round11.md). Standard library only.

  round11.py RESULTS.csv [N]     N = runs per cell planned (default 10); refuses an incomplete round
As round10.py with another release rule: the candidate no longer has to be as fast as v0.3.0 (round 10 failed on that), but
the speedups the agent states must agree with the judge."""
import csv
import itertools
import os
import random
import subprocess
import sys
from statistics import mean

TASKS, PRIMARY = ("matmul", "hotspot"), ("context", "api_requests", "duration_s")
SECONDARY = ("speedup", "rss_ratio", "tool_calls", "wz_calls", "cost_usd", "output_tokens")


def permutation(a, b):
    """Exact two-sided test on the difference of the means: all arrangements."""
    z, n = a + b, len(a)
    total, seen = sum(z), abs(mean(a) - mean(b))
    hit = count = 0
    for c in itertools.combinations(z, n):
        s = sum(c)
        count += 1
        hit += abs(s / n - (total - s) / len(b)) >= seen - 1e-9 * max(1, seen)
    return hit / count


def ratio_interval(a, b, draws=10000):
    """95% bootstrap interval of mean(b) / mean(a) - 1."""
    r = random.Random(10)
    x = sorted(mean(r.choices(b, k=len(b))) / mean(r.choices(a, k=len(a))) - 1 for _ in range(draws))
    return x[int(0.025 * draws)], x[int(0.975 * draws) - 1]


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    rows, n = list(csv.DictReader(open(sys.argv[1]))), int(sys.argv[2]) if len(sys.argv) > 2 else 10
    for r in rows:
        r["context"] = sum(float(r[k]) for k in ("input_tokens", "cache_read", "cache_write"))

    def cell(task, arm, metric):
        return [float(r[metric]) for r in rows if r["task"] == task and r["arm"] == arm]

    sizes = {(t, a): len(cell(t, a, "context")) for t in TASKS for a in ("baseline", "wz030", "wz040")}
    print("runs", sizes)
    if any(v != n for v in sizes.values()):
        sys.exit("incomplete: no outcome is looked at")

    print("\nprimary: wz040 against baseline, exact permutation test, Holm over six")
    tests = sorted((permutation(cell(t, "baseline", m), cell(t, "wz040", m)), t, m) for t in TASKS for m in PRIMARY)
    held, so_far = {}, 0
    for i, (p, t, m) in enumerate(tests):
        so_far = max(so_far, min(1, p * (len(tests) - i)))
        a, b = cell(t, "baseline", m), cell(t, "wz040", m)
        held[t, m] = so_far < 0.05 and mean(b) < mean(a)
        print(f"  {t:8}{m:13}{mean(a):11.1f} -> {mean(b):11.1f} {mean(b) / mean(a) - 1:+7.1%}  p {p:.5f}  Holm {so_far:.5f}"
              f"  {'holds' if held[t, m] else '-'}")

    print("\nsecondary: wz040 against wz030, difference and 95% bootstrap interval")
    for t in TASKS:
        for m in PRIMARY:
            a, b = cell(t, "wz030", m), cell(t, "wz040", m)
            lo, hi = ratio_interval(a, b)
            says = "worse" if lo > 0.15 else "not worse" if hi < 0.15 else "cannot tell"
            print(f"  {t:8}{m:13}{mean(a):11.1f} -> {mean(b):11.1f} {mean(b) / mean(a) - 1:+7.1%}  [{lo:+.1%}, {hi:+.1%}]  {says}")

    print("\nsecondary: all arms, means (uncorrected p against baseline)")
    for t in TASKS:
        for m in SECONDARY:
            base = cell(t, "baseline", m)
            text = "  ".join(f"{a} {mean(cell(t, a, m)):.4g} (p {permutation(base, cell(t, a, m)):.3f})" for a in ("wz030", "wz040"))
            print(f"  {t:8}{m:14} baseline {mean(base):.4g}  {text}")
        print(f"  {t:8}passed         " + "  ".join(
            f"{a} {sum(r['pass'] == 'pass' for r in rows if r['task'] == t and r['arm'] == a)}/{n}" for a in ("baseline", "wz030", "wz040")))

    quality = os.path.join(os.path.dirname(os.path.abspath(__file__)), "report_quality.py")
    scored = list(csv.DictReader(subprocess.run([sys.executable, quality, sys.argv[1]], capture_output=True, text=True,
                                                encoding="utf-8", check=True).stdout.splitlines()))
    agree = {(t, a): [int(r["speedup_correct"]) for r in scored if r["task"] == t and r["arm"] == a]
             for t in TASKS for a in ("baseline", "wz030", "wz040")}
    print("\nstated speedup within 30% of the judge (report_quality.py)")
    for t in TASKS:
        print(f"  {t:8}" + "  ".join(f"{a} {sum(agree[t, a])}/{len(agree[t, a])}" for a in ("baseline", "wz030", "wz040")))

    passed = {a: sum(r["pass"] == "pass" for r in rows if r["arm"] == a) for a in ("baseline", "wz040")}
    rules = {"all six primary tests hold": all(held.values()),
             "stated speedup agrees in at least 80% of the candidate's runs, both tasks":
                 all(len(agree[t, "wz040"]) == n and sum(agree[t, "wz040"]) >= 0.8 * n for t in TASKS),
             "the candidate passes the judge no less often than the baseline": passed["wz040"] >= passed["baseline"]}
    print("\nrelease rule:", "met" if all(rules.values()) else "NOT met")
    for rule, ok in rules.items():
        print("  ", "yes" if ok else "NO ", rule)


main()
