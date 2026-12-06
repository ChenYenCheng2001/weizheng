#!/usr/bin/env python3
"""Analysis of round 16, written before any run (PREREG-round16.md). Standard library only.

  round16.py RESULTS.csv [N]     N = runs per cell planned (default 10); refuses an incomplete round
Three tasks from real projects (real.py): sqlparse, markdown, cjson, judged without wz. Three arms: baseline (no rules, no wz;
hyperfine is installed), hf4 (hyperfine with the tuned rules of rounds 14 and 15 and peakmem), wz040 (the candidate).
Six tests (context, requests, wall time, each against baseline (A) and hf4 (B)), Bonferroni: p times 6 < 0.05. Each test pools the
three tasks: the statistic is the mean over tasks of the difference of mean logarithms, and arms are permuted within a task.
Validity first: RESULTS.leftover must say 0, and in each arm at most 2 of 30 runs may hold a tool call of 119 s or more or have no
end; otherwise the round makes no claim. Two-sided, 200,000 random arrangements, seed fixed."""
import csv
import glob
import json
import math
import os
import random
import re
import subprocess
import sys
from datetime import datetime
from statistics import mean

here = os.path.dirname(os.path.abspath(__file__))
DRAWS = 200_000
TASKS, PRIMARY = ("sqlparse", "markdown", "cjson"), ("context", "api_requests", "duration_s")
ARMS = ("baseline", "hf4", "wz040")
FAMILIES = (("A", "baseline", "wz040 against no rules, no wz"), ("B", "hf4", "wz040 against hyperfine with tuned rules"))
SECONDARY = ("speedup", "tool_calls", "cost_usd", "output_tokens")


def logs(x):
    return [math.log(v) for v in x]


def permutation(pairs):
    """pairs: per task (control, wz). Two-sided p of the mean over tasks of the difference of mean logarithms."""
    r = random.Random(16)
    z = [(logs(a) + logs(b), len(a)) for a, b in pairs]

    def stat(parts):
        return mean(mean(v[n:]) - mean(v[:n]) for v, n in parts)
    seen, hit = abs(stat(z)), 0
    for _ in range(DRAWS):
        hit += abs(stat([(r.sample(v, len(v)), n) for v, n in z])) >= seen - 1e-12
    return (hit + 1) / (DRAWS + 1)


def effect(pairs):
    return math.exp(mean(mean(logs(b)) - mean(logs(a)) for a, b in pairs)) - 1


def ratio_interval(pairs, draws=10000):
    """95% bootstrap interval of the pooled effect, resampling within a cell."""
    r = random.Random(10)
    x = sorted(effect([(r.choices(a, k=len(a)), r.choices(b, k=len(b))) for a, b in pairs]) for _ in range(draws))
    return x[int(0.025 * draws)], x[int(0.975 * draws) - 1]


def script(name, *args):
    return subprocess.run([sys.executable, os.path.join(here, name), *args], capture_output=True, text=True, encoding="utf-8", check=True)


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
    path = sys.argv[1]
    rows, n = list(csv.DictReader(open(path))), int(sys.argv[2]) if len(sys.argv) > 2 else 10
    for r in rows:
        r["context"] = sum(float(r[k]) for k in ("input_tokens", "cache_read", "cache_write"))

    def cell(task, arm, metric):
        return [float(r[metric]) for r in rows if r["task"] == task and r["arm"] == arm]

    def pairs(control, metric):
        return [(cell(t, control, metric), cell(t, "wz040", metric)) for t in TASKS]

    sizes = {(t, a): len(cell(t, a, "context")) for t in TASKS for a in ARMS}
    print("runs", sizes)
    if any(v != n for v in sizes.values()):
        sys.exit("incomplete: no outcome is looked at")
    left = open(re.sub(r"\.csv$", ".leftover", path)).read().split()[0]
    bad = {a: broken(path, a) for a in ARMS}
    valid = left == "0" and all(c <= 2 and t == 3 * n for c, t in bad.values())
    print("validity: processes left", left, " runs with a call of 119 s or more or no end", bad, "->", "valid" if valid else "INVALID, no claim")

    claims, line = {f: [] for f, _, _ in FAMILIES}, {}
    tests = sorted((permutation(pairs(control, m)), f, control, m) for f, control, _ in FAMILIES for m in PRIMARY)
    for p, f, control, m in tests:
        e, (lo, hi), corrected = effect(pairs(control, m)), ratio_interval(pairs(control, m)), min(1, p * len(tests))
        held = corrected < 0.05 and e < 0
        if held:
            claims[f].append(m)
        line[f, m] = f"  pooled   {m:13}{e:+7.1%}  [{lo:+.1%}, {hi:+.1%}]  p {p:.5f}  x6 {corrected:.5f}  {'holds' if held else '-'}"
    for f, control, title in FAMILIES:
        print(f"\n{f}: {title}")
        for m in PRIMARY:
            print(line[f, m])
            for t in TASKS:
                a, b = mean(cell(t, control, m)), mean(cell(t, "wz040", m))
                print(f"    {t:9}{m:13}{a:11.1f} -> {b:11.1f} {b / a - 1:+7.1%}")

    print("\nsecondary (uncorrected, means)")
    for t in TASKS:
        for m in SECONDARY:
            print(f"  {t:9}{m:14}" + "  ".join(f"{a} {mean(cell(t, a, m)):.4g}" for a in ARMS))
        print(f"  {t:9}passed the judge " + "  ".join(f"{a} {sum(r['pass'] == 'pass' for r in rows if r['task'] == t and r['arm'] == a)}/{n}" for a in ARMS))
    quality = list(csv.DictReader(script("report_quality.py", path).stdout.splitlines()))
    print("\nstated speedup within 30% of the judge (a plain timer, not wz)")
    for t in TASKS:
        print(f"  {t:9}" + "  ".join(f"{a} {sum(int(r['speedup_correct']) for r in quality if r['task'] == t and r['arm'] == a)}/{n}" for a in ARMS))
    print("\nbehaviour (behaviour.py)")
    print(script("behaviour.py", path).stdout)
    for family, control, _ in FAMILIES:
        print(f"family {family}: the public text may say that wz needs less than {control} on these three tasks for",
              (claims[family] or "nothing") if valid else "nothing: the round is invalid")


if __name__ == "__main__":
    main()
