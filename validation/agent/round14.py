#!/usr/bin/env python3
"""Analysis of round 14, written before any run (PREREG-round14.md). Standard library only.

  round14.py RESULTS.csv WORK_DIR [N]     N = runs per cell planned (default 20); refuses an incomplete round
Two arms: hf4 (hyperfine, 3 runs, peakmem for memory, cmp for output: rules-hyperfine-tuned2.md) and wz040 (the candidate).
It repeats round 13, whose hyperfine rules held a command that could hang. Validity comes first: RESULTS.leftover must say 0, and
in each arm at most 2 runs may hold a tool call of 119 s or more or have no end; otherwise the round makes no claim.
Two-sided permutation tests on the difference of the means, 200,000 random arrangements, seed fixed."""
import csv
import glob
import json
import os
import random
import re
import subprocess
import sys
from datetime import datetime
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
ARMS = ("hf4", "wz040")
SECONDARY = ("speedup", "rss_ratio", "tool_calls", "cost_usd", "output_tokens")


def fisher(a, n, b, m):
    k, total = a + b, n + m
    p = lambda i: comb(n, i) * comb(m, k - i) / comb(total, k)
    seen = p(a)
    return min(1.0, sum(p(i) for i in range(max(0, k - m), min(n, k) + 1) if p(i) <= seen * (1 + 1e-9)))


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
    valid = left == "0" and all(c <= 2 and t == 2 * n for c, t in bad.values())
    print("validity: processes left", left, " runs with a call of 119 s or more or no end", bad, "->", "valid" if valid else "INVALID, no claim")

    print("\nwz040 against hyperfine with tuned rules (what the public text may say)")
    tests = sorted((permutation(cell(t, "hf4", m), cell(t, "wz040", m)), t, m) for t in TASKS for m in PRIMARY)
    held, so_far = {}, 0
    for i, (p, t, m) in enumerate(tests):
        so_far = max(so_far, min(1, p * (len(tests) - i)))
        a, b = cell(t, "hf4", m), cell(t, "wz040", m)
        held[t, m] = so_far < 0.05 and mean(b) < mean(a)
        lo, hi = ratio_interval(a, b)
        print(f"  {t:8}{m:13}{mean(a):11.1f} -> {mean(b):11.1f} {mean(b) / mean(a) - 1:+7.1%}  [{lo:+.1%}, {hi:+.1%}]  p {p:.5f}  Holm {so_far:.5f}"
              f"  {'holds' if held[t, m] else '-'}")

    print("\nsecondary (uncorrected)")
    for t in TASKS:
        for m in SECONDARY:
            x, y = cell(t, "hf4", m), cell(t, "wz040", m)
            print(f"  {t:8}{m:14} hf4 {mean(x):.4g}  wz040 {mean(y):.4g} (p {permutation(x, y):.3f})")
        print(f"  {t:8}passed the judge " + "  ".join(f"{a} {sum(r['pass'] == 'pass' for r in rows if r['task'] == t and r['arm'] == a)}/{n}" for a in ARMS))
    for limit in (11, 13):
        a, b = (sum(x >= limit for x in cell("matmul", arm, "speedup")) for arm in ARMS)
        print(f"  matmul runs with a speedup of {limit} or more: hf4 {a}/{n}  wz040 {b}/{n} (Fisher p {fisher(a, n, b, n):.3f})")

    quality = list(csv.DictReader(script("report_quality.py", path).stdout.splitlines()))
    agree = {(t, a): sum(int(r["speedup_correct"]) for r in quality if r["task"] == t and r["arm"] == a) for t in TASKS for a in ARMS}
    hidden = list(csv.DictReader(script("hidden.py", path, work).stdout.splitlines()))
    right = {(t, a): sum(r["right"] == r["inputs"] for r in hidden if r["task"] == t and r["arm"] == a) for t in TASKS for a in ARMS}
    print("\nstated speedup within 30% of the judge, and right on every hidden input")
    for t in TASKS:
        print(f"  {t:8}speedup " + "  ".join(f"{a} {agree[t, a]}/{n}" for a in ARMS) + "   hidden " + "  ".join(f"{a} {right[t, a]}/{n}" for a in ARMS))
    print("\nbehaviour (behaviour.py)")
    print(script("behaviour.py", path).stdout)
    print("positioning: the public text may say wz needs less than hyperfine with tuned rules for",
          ([k for k, ok in held.items() if ok] or "nothing") if valid else "nothing: the round is invalid")


main()
