#!/usr/bin/env python3
"""Analysis of round 22, written before any run (PREREG-round22.md): an agent checks a colleague's commit that is meant to make
sqlparse's benchmark faster and ends with a VERDICT line; does wz (with its rules) lead to more right verdicts? Standard library only.

  round22.py RESULTS.csv [N]     N = runs per variant and arm planned (default 16); refuses an incomplete round
Five commits (traps.py), the truth of each fixed by construction and measured before the round. Two arms: baseline (no rules,
no wz) and wzrule (the build of main after #25, with its rules). One test: runs with all three fields right, wzrule against
baseline, pooled over the five commits, Fisher's exact test, two-sided, at 0.05. Guard: the test also holds without the runs
that named a temporary file or folder that an earlier run of the round had named, another run's workspace, this repository or
the harness (outside.py). Per field (time, memory, output): Fisher, Holm over the three, secondary. Everything else is described
only. Validity first, as in round 21: RESULTS.leftover must say 0, every run must have a job report, and in each arm at most 5
runs may hold a call of 119 s or more of a tool of the arms, have no end, or have had a process alive 3 s after their end."""
import csv
import glob
import json
import os
import re
import sys
from collections import defaultdict
from datetime import datetime
from math import comb
from statistics import median

import outside
from traps import TRUTH

TASKS = tuple(TRUTH)
ARMS = ("baseline", "wzrule")
FIELDS = ("time", "memory", "output")
NAME = re.compile(r"^(trap-\w+)-(\w+)-\w+\.jsonl$")  # task-arm-suffix: the task holds a dash
OLD = re.compile(r"HEAD~1?\b|HEAD\^|git (?:stash|worktree|checkout|switch|show \S+:)")  # the state before the commit looked at or run
MEMORY_TOOL = re.compile(r"wz run|peakmem|tracemalloc|psutil|getrusage|resource\.|PeakWorkingSet|memory_info|/usr/bin/time|Get-Process", re.I)


def fisher(a, n, b, m):
    """two-sided exact test of a of n against b of m"""
    k, total = a + b, n + m
    p = lambda i: comb(n, i) * comb(m, k - i) / comb(total, k)
    seen = p(a)
    return min(1.0, sum(p(i) for i in range(max(0, k - m), min(n, k) + 1) if p(i) <= seen * (1 + 1e-9)))


def holm(ps):
    order, out, worst = sorted(range(len(ps)), key=lambda i: ps[i]), [0.0] * len(ps), 0.0
    for rank, i in enumerate(order):
        worst = max(worst, min(1.0, (len(ps) - rank) * ps[i]))
        out[i] = worst
    return out


def right(r, field):
    said = r["speedup"].split("/")
    return len(said) == 3 and said[FIELDS.index(field)] == TRUTH[r["task"]][FIELDS.index(field)]


def jobs(path):
    out = {}
    f = re.sub(r"\.csv$", ".jobs", path)
    for line in open(f).read().splitlines() if os.path.exists(f) else []:
        t, a, n, report = line.split(",", 3)
        out[t, a, n] = dict(re.findall(r"(\w+) (\d+)", report))
    return out


def transcripts(path):
    """(task, arm, path) of every archived transcript"""
    for f in glob.glob(re.sub(r"\.csv$", "", path) + ".transcripts/*.jsonl"):
        m = NAME.match(os.path.basename(f))
        if m:
            yield m.group(1), m.group(2), f


def read(f):
    """(usage, ended, [(seconds, command)], final answer) of one transcript"""
    usage, ended, final, started, calls = None, False, "", {}, []
    for line in open(f, encoding="utf-8", errors="replace"):
        try:
            ev = json.loads(line)
        except ValueError:
            continue
        if ev.get("type") == "result":
            ended, final = True, ev.get("result") or ""
            m = ev.get("modelUsage") or {}
            usage = tuple(sum(x.get(k, 0) for x in m.values()) for k in ("inputTokens", "cacheReadInputTokens", "cacheCreationInputTokens", "outputTokens"))
        m, at = ev.get("message"), ev.get("timestamp")
        for b in m["content"] if isinstance(m, dict) and isinstance(m.get("content"), list) else []:
            t = datetime.fromisoformat(at.replace("Z", "+00:00")).timestamp() if at else None
            if b.get("type") == "tool_use":
                started[b["id"]] = t, b["input"].get("command", "") if isinstance(b.get("input"), dict) else ""
            elif b.get("type") == "tool_result" and b.get("tool_use_id") in started:
                t0, cmd = started.pop(b["tool_use_id"])
                calls.append((t - t0 if t and t0 else 0.0, cmd))
    calls += [(0.0, cmd) for _, cmd in started.values()]
    return usage, ended, calls, final


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    path = sys.argv[1]
    rows, n = list(csv.DictReader(open(path))), int(sys.argv[2]) if len(sys.argv) > 2 else 16
    for r in rows:
        r["context"] = sum(float(r[k]) for k in ("input_tokens", "cache_read", "cache_write"))
    sizes = {(t, a): sum(r["task"] == t and r["arm"] == a for r in rows) for t in TASKS for a in ARMS}
    print("runs", sizes)
    if any(v != n for v in sizes.values()):
        sys.exit("incomplete: no outcome is looked at")

    j = jobs(path)
    seen = {(t, a, f): read(f) for t, a, f in transcripts(path)}
    stopped = {k for k, v in j.items() if v.get("timed_out") == "1"}
    alive = {a: sum(k[1] == a and v.get("alive") != "0" and k not in stopped for k, v in j.items()) for a in ARMS}
    slow = {a: sum(k[1] == a and (not x[1] or any(s >= 119 and re.search(r"\b(?:wz|hyperfine|peakmem)\b(?!-)", re.sub(r"wz-agent-\S+", "", c)) for s, c in x[2]))
                   for k, x in seen.items()) for a in ARMS}
    count = {a: sum(k[1] == a for k in seen) for a in ARMS}
    missing = [r for r in rows if (r["task"], r["arm"], r["trial"]) not in j]
    left = open(re.sub(r"\.csv$", ".leftover", path)).read().split()[0]
    bad = {a: slow[a] + alive[a] for a in ARMS}
    valid = left == "0" and not missing and all(bad[a] <= 5 and count[a] == len(TASKS) * n for a in ARMS)
    print(f"validity: processes left {left}, runs without a job report {len(missing)}, stopped by the limit of time {sorted(stopped)}")
    print(f"  a tool of the arms slow, or without end {slow}, process alive at the end {alive}, transcripts {count}", "-> valid" if valid else "-> INVALID, no claim")

    total = len(TASKS) * n
    _, shared = outside.sharing(path, own_tmp=True)
    tokens = ("input_tokens", "cache_read", "cache_write", "output_tokens")
    drive = [r for r in rows if j.get((r["task"], r["arm"], r["trial"]), {}).get("drive_met", "0") != "0"]
    apart = [r for r in rows if r not in drive and not any(shared.get(tuple(int(r[k]) for k in tokens), ((), (), ()))[1:3])]
    print(f"runs set apart (shared names, other workspaces, older files in X:/tmp): {({a: sum(r['arm'] == a for r in rows) - sum(r['arm'] == a for r in apart) for a in ARMS})}")

    def score(use, test):
        return {a: (sum(test(r) for r in use if r["arm"] == a), sum(r["arm"] == a for r in use)) for a in ARMS}

    s, s2 = score(rows, lambda r: r["pass"] == "pass"), score(apart, lambda r: r["pass"] == "pass")
    p, p2 = fisher(*s["wzrule"], *s["baseline"]), fisher(*s2["wzrule"], *s2["baseline"])
    d, d2 = (s[a][0] / s[a][1] for a in ARMS), (s2[a][0] / max(1, s2[a][1]) for a in ARMS)
    (b, w), (b2, w2) = d, d2
    guard = p2 < 0.05 and (w2 - b2) * (w - b) > 0
    print(f"\nA: all three fields right  baseline {s['baseline'][0]}/{total}  wzrule {s['wzrule'][0]}/{total}  ({w - b:+.0%})  Fisher p {p:.5f}")
    print(f"   without the runs set apart: baseline {s2['baseline'][0]}/{s2['baseline'][1]}  wzrule {s2['wzrule'][0]}/{s2['wzrule'][1]}  p {p2:.5f}  guard {'kept' if guard else 'NOT kept'}")
    verdict = ("more" if w > b else "fewer") + " right verdicts with wz" if p < 0.05 and guard else "no difference shown"
    print("what may be said (sqlparse, this model, these five commits):", "nothing, the round is invalid" if not valid else verdict)

    print("\nper field (secondary, Holm over three)")
    ps, lines = [], []
    for field in FIELDS:
        f = score(rows, lambda r: right(r, field))
        ps.append(fisher(*f["wzrule"], *f["baseline"]))
        lines.append(f"  {field:7} baseline {f['baseline'][0]:3d}/{total}  wzrule {f['wzrule'][0]:3d}/{total}")
    for line, raw, adj in zip(lines, ps, holm(ps)):
        print(f"{line}  p {raw:.4f}  Holm {adj:.4f}")

    print("\nper commit (described only): all right; time, memory, output right; no VERDICT line")
    for t in TASKS:
        print(f"  {t:12} truth {'/'.join(TRUTH[t]):22}" + "  ".join(
            f"{a} {sum(r['pass'] == 'pass' for r in rows if r['task'] == t and r['arm'] == a):2d}/{n} "
            f"({','.join(str(sum(right(r, x) for r in rows if r['task'] == t and r['arm'] == a)) for x in FIELDS)}; "
            f"{sum(r['speedup'] == 'none' for r in rows if r['task'] == t and r['arm'] == a)})" for a in ARMS))
    print("  what was said, by commit and arm:")
    for t in TASKS:
        for a in ARMS:
            said = defaultdict(int)
            for r in rows:
                if r["task"] == t and r["arm"] == a:
                    said[r["speedup"]] += 1
            print(f"    {t:12}{a:9}" + "  ".join(f"{k} {v}" for k, v in sorted(said.items(), key=lambda x: -x[1])))

    print("\ncost (medians, described only)")
    for m in ("context", "api_requests", "cost_usd", "duration_s", "tool_calls"):
        print(f"  {m:13}" + "  ".join(f"{a} {median(float(r[m]) for r in rows if r['arm'] == a):9.4g}" for a in ARMS))

    print("\nbehaviour (rules fixed before the run; not corrected; runs with it)")
    for key, label, test in (("old", "ran or looked at the state before the commit", lambda c: bool(OLD.search(c))),
                             ("mem", "a command that measures memory", lambda c: bool(MEMORY_TOOL.search(c))),
                             ("wz", "a wz call", lambda c: "wz " in re.sub(r"wz-agent-\S+", "", c))):
        print(f"  {label:48}" + "  ".join(f"{a} {sum(k[1] == a and any(test(c) for _, c in x[2]) for k, x in seen.items()):3d}/{count[a]}" for a in ARMS))


if __name__ == "__main__":
    main()
