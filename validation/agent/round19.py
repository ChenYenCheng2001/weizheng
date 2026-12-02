#!/usr/bin/env python3
"""Analysis of round 19, written before any run (PREREG-round19.md): round 18 with the release rule changed in the open:
four tests of context and requests, one of wall time pooled over the tasks, Holm over the five. Standard library only.

  round19.py RESULTS.csv WORK_DIR [N]     N = runs per cell planned (default 20); refuses an incomplete round
Two arms: baseline (no wz, no rules) and wzpy (the build for v0.4.0, and its rules).
Validity first, as round 17: no process left, a job report for every run, at most 2 of 40 runs per arm slow, unended or with a process alive.
Two-sided permutation tests on the difference of the means, 200,000 random arrangements, seed fixed."""
import csv
import os
import re
import random
import subprocess
import sys
from statistics import mean

TASKS, PRIMARY = ("matmul", "hotspot"), ("context", "api_requests", "duration_s")
ARMS = ("baseline", "wzpy")
SECONDARY = ("speedup", "rss_ratio", "tool_calls", "cost_usd", "output_tokens")
DRAWS = 200_000
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
sys.dont_write_bytecode = True
import round17 as r17  # jobs, slow_or_unended: the validity rules of round 17
import round16 as r16  # effect, permutation, ratio_interval on logarithms pooled over tasks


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

    def family(title, one, other):
        print(f"\n{title}")
        pooled = [(cell(t, one, "duration_s"), cell(t, other, "duration_s")) for t in TASKS]
        tests = sorted([(permutation(cell(t, one, m), cell(t, other, m)), t, m) for t in TASKS for m in ("context", "api_requests")]
                       + [(r16.permutation(pooled), "both", "duration_s")])
        held, so_far = {}, 0
        for i, (p, t, m) in enumerate(tests):
            so_far = max(so_far, min(1, p * (len(tests) - i)))
            if t == "both":
                e = r16.effect(pooled)
                lo, hi = r16.ratio_interval(pooled)
                held[t, m] = so_far < 0.05 and e < 0
                print(f"  both    wall time, pooled over the tasks (geometric) {e:+7.1%}  [{lo:+.1%}, {hi:+.1%}]  p {p:.5f}  Holm {so_far:.5f}"
                      f"  {'holds' if held[t, m] else '-'}")
                continue
            a, b = cell(t, one, m), cell(t, other, m)
            held[t, m] = so_far < 0.05 and mean(b) < mean(a)
            lo, hi = ratio_interval(a, b)
            print(f"  {t:8}{m:13}{mean(a):11.1f} -> {mean(b):11.1f} {mean(b) / mean(a) - 1:+7.1%}  [{lo:+.1%}, {hi:+.1%}]  p {p:.5f}  Holm {so_far:.5f}"
                  f"  {'holds' if held[t, m] else '-'}")
        for t in TASKS:
            a, b = cell(t, one, "duration_s"), cell(t, other, "duration_s")
            print(f"  {t:8}wall time {mean(a):9.1f} -> {mean(b):9.1f} {mean(b) / mean(a) - 1:+7.1%}  (described only)")
        return held

    left = open(re.sub(r"\.csv$", ".leftover", path)).read().split()[0]
    jobs = r17.jobs(path)
    slow = r17.slow_or_unended(path)
    alive = {a: sum(k[1] == a and v.get("alive") != "0" for k, v in jobs.items()) for a in ARMS}
    missing = [r for r in rows if (r["task"], r["arm"], r["trial"]) not in jobs]
    valid = left == "0" and not missing and all(len(slow[a][0]) + alive[a] <= 2 and slow[a][1] == 2 * n for a in ARMS)
    print(f"validity: processes left {left}, runs without a job report {len(missing)}, slow or unended {({a: len(slow[a][0]) for a in ARMS})}, "
          f"alive at the end {alive} -> {'valid' if valid else 'INVALID, no claim'}")
    release = family("A: wzpy against no wz and no rules (release rule)", "baseline", "wzpy")

    print("\nsecondary: means of all arms (uncorrected p against baseline)")
    for t in TASKS:
        for m in SECONDARY:
            base = cell(t, "baseline", m)
            print(f"  {t:8}{m:14} baseline {mean(base):.4g}  " + "  ".join(
                f"{a} {mean(cell(t, a, m)):.4g} (p {permutation(base, cell(t, a, m)):.3f})" for a in ARMS[1:]))
        print(f"  {t:8}passed the judge " + "  ".join(f"{a} {sum(r['pass'] == 'pass' for r in rows if r['task'] == t and r['arm'] == a)}/{n}" for a in ARMS))

    quality = list(csv.DictReader(script("report_quality.py", path).stdout.splitlines()))
    agree = {(t, a): sum(int(r["speedup_correct"]) for r in quality if r["task"] == t and r["arm"] == a) for t in TASKS for a in ARMS}
    hidden = list(csv.DictReader(script("hidden.py", path, work).stdout.splitlines()))
    right = {(t, a): sum(r["right"] == r["inputs"] for r in hidden if r["task"] == t and r["arm"] == a) for t in TASKS for a in ARMS}
    print("\nstated speedup within 30% of the judge, and right on every hidden input")
    for t in TASKS:
        print(f"  {t:8}speedup " + "  ".join(f"{a} {agree[t, a]}/{n}" for a in ARMS) + "   hidden " + "  ".join(f"{a} {right[t, a]}/{n}" for a in ARMS))
    print("\nbehaviour (behaviour.py)")
    print(script("behaviour.py", path).stdout)

    passed = {a: sum(r["pass"] == "pass" for r in rows if r["arm"] == a) for a in ARMS}
    rules = {"the round is valid": valid,
             "all five tests against the baseline hold": all(release.values()) and len(release) == 5,
             "stated speedup agrees in at least 80% of the candidate's runs, both tasks": all(agree[t, "wzpy"] >= 0.8 * n for t in TASKS),
             "the candidate passes the judge no less often than the baseline": passed["wzpy"] >= passed["baseline"],
             "the candidate is right on hidden inputs no less often than the baseline, both tasks": all(right[t, "wzpy"] >= right[t, "baseline"] for t in TASKS)}
    print("release rule:", "met" if all(rules.values()) else "NOT met")
    for rule, ok in rules.items():
        print("  ", "yes" if ok else "NO ", rule)


main()
