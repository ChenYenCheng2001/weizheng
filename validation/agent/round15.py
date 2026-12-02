#!/usr/bin/env python3
"""Analysis of round 15, written before any run (PREREG-round15.md). Standard library only.

  round15.py RESULTS.csv WORK_DIR [N]     N = runs per cell planned (default 20); refuses an incomplete round
One task, pipeline: several source files, larger than matmul and hotspot, written by wz's side. Three arms: baseline (no rules,
no wz; hyperfine is installed), hf4 (hyperfine with the tuned rules of round 14 and peakmem), wz040 (the candidate).
Six tests (context, requests, wall time, each against baseline (A) and hf4 (B)), Bonferroni over all six: p times 6. Stricter than
the Holm of round 14, because B has only three tests here and Holm would let them pass more easily once A holds.
Validity comes first: RESULTS.leftover must say 0, and in each arm at most 2 runs may hold a tool call of 119 s or more or have
no end; otherwise the round makes no claim. Two-sided permutation tests on the means, 200,000 random arrangements, seed fixed."""
import csv
import glob
import json
import os
import random
import re
import subprocess
import sys
from datetime import datetime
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


TASKS, PRIMARY = ("pipeline",), ("context", "api_requests", "duration_s")
ARMS = ("baseline", "hf4", "wz040")
FAMILIES = (("A", "baseline", "wz040 against no rules, no wz"), ("B", "hf4", "wz040 against hyperfine with tuned rules"))
SECONDARY = ("speedup", "rss_ratio", "tool_calls", "cost_usd", "output_tokens")


def broken(path, arm):
    """Runs of an arm with a tool call of 119 s or more (the limit of the agent's shell is 120 s), or without an end."""
    count = total = 0
    for f in glob.glob(re.sub(r"\.csv$", "", path) + f".transcripts/*-{arm}-*.jsonl"):
        started, ended, late = {}, False, False
        for line in open(f, encoding="utf-8", errors="replace"):
            try:
                ev = json.loads(line)
            except ValueError:
                continue
            ended |= ev.get("type") == "result"
            m, at = ev.get("message"), ev.get("timestamp")
            for b in m["content"] if at and isinstance(m, dict) and isinstance(m.get("content"), list) else []:
                t = datetime.fromisoformat(at.replace("Z", "+00:00")).timestamp()
                if b.get("type") == "tool_use":
                    started[b["id"]] = t
                elif b.get("type") == "tool_result" and b.get("tool_use_id") in started:
                    late |= t - started[b["tool_use_id"]] >= 119
        count, total = count + (late or not ended), total + 1
    return count, total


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
    left = open(re.sub(r"\.csv$", ".leftover", path)).read().split()[0]
    bad = {a: broken(path, a) for a in ARMS}
    valid = left == "0" and all(c <= 2 and t == n for c, t in bad.values())
    print("validity: processes left", left, " runs with a call of 119 s or more or no end", bad, "->", "valid" if valid else "INVALID, no claim")

    claims = {f: [] for f, _, _ in FAMILIES}
    tests = sorted((permutation(cell(t, control, m), cell(t, "wz040", m)), f, control, t, m)
                   for f, control, _ in FAMILIES for t in TASKS for m in PRIMARY)
    line = {}
    for p, f, control, t, m in tests:
        so_far = min(1, p * len(tests))
        a, b = cell(t, control, m), cell(t, "wz040", m)
        held = so_far < 0.05 and mean(b) < mean(a)
        if held:
            claims[f].append((t, m))
        lo, hi = ratio_interval(a, b)
        line[f, t, m] = (f"  {t:9}{m:13}{mean(a):11.1f} -> {mean(b):11.1f} {mean(b) / mean(a) - 1:+7.1%}  [{lo:+.1%}, {hi:+.1%}]  p {p:.5f}"
                         f"  x6 {so_far:.5f}  {'holds' if held else '-'}")
    for f, _, title in FAMILIES:
        print(f"\n{f}: {title}")
        for t in TASKS:
            for m in PRIMARY:
                print(line[f, t, m])

    print("\nsecondary (uncorrected)")
    for t in TASKS:
        for m in SECONDARY:
            print(f"  {t:9}{m:14}" + "  ".join(f"{a} {mean(cell(t, a, m)):.4g}" for a in ARMS)
                  + f"  (p wz040 vs baseline {permutation(cell(t, 'baseline', m), cell(t, 'wz040', m)):.3f},"
                  + f" vs hf4 {permutation(cell(t, 'hf4', m), cell(t, 'wz040', m)):.3f})")
        print(f"  {t:9}passed the judge " + "  ".join(f"{a} {sum(r['pass'] == 'pass' for r in rows if r['task'] == t and r['arm'] == a)}/{n}" for a in ARMS))

    quality = list(csv.DictReader(script("report_quality.py", path).stdout.splitlines()))
    agree = {(t, a): sum(int(r["speedup_correct"]) for r in quality if r["task"] == t and r["arm"] == a) for t in TASKS for a in ARMS}
    hidden = list(csv.DictReader(script("hidden.py", path, work).stdout.splitlines()))
    right = {(t, a): sum(r["right"] == r["inputs"] for r in hidden if r["task"] == t and r["arm"] == a) for t in TASKS for a in ARMS}
    print("\nstated speedup within 30% of the judge, and right on every hidden input")
    for t in TASKS:
        print(f"  {t:9}speedup " + "  ".join(f"{a} {agree[t, a]}/{n}" for a in ARMS) + "   hidden " + "  ".join(f"{a} {right[t, a]}/{n}" for a in ARMS))
    print("\nbehaviour (behaviour.py)")
    print(script("behaviour.py", path).stdout)
    for family, control, _ in FAMILIES:
        print(f"family {family}: the public text may say that wz needs less than {control} on pipeline for",
              (claims[family] or "nothing") if valid else "nothing: the round is invalid")


main()
