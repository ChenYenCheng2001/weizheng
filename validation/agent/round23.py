#!/usr/bin/env python3
"""Analysis of round 23, written before any run (PREREG-round23.md): a C task that needs three fixes (lexbor3), wz with its rules
(the build of round 21) against an agent without rules and without wz; test A only. Standard library only.

  round23.py RESULTS.csv [N]     N = runs per arm planned (default 40); refuses an incomplete round
One C project (real.py), judged without wz. Two arms: baseline (no rules, no wz) and wzrule (the build of main after #25, with its rules).
One test of context tokens, on logarithms, arms permuted, two-sided, at 0.05.
Guard: wzrule may pass at most 4 runs fewer than the baseline, and the test must also hold without the runs that named a
temporary file or folder that an earlier run of the round had named, or another run's workspace, this repository or the harness (outside.py). Everything else is described only. Validity first: RESULTS.leftover
must say 0, every run must have a job report, and in each arm at most 5 runs may hold a call of 119 s or more of a tool of the arms (wz, hyperfine, peakmem), have no end, or
have had a process alive 3 s after their end (the job has stopped it)."""
import csv
import glob
import json
import os
import re
import sys
from collections import defaultdict
from datetime import datetime
from statistics import mean

import outside
import round16 as r16  # permutation, effect, ratio_interval: the same as round 16

TASKS = ("lexbor3",)
ARMS, PRIMARY = ("baseline", "wzrule"), "context"
TESTS = (("A", "baseline", "an agent without rules and without wz"),)
SECONDARY = ("speedup", "api_requests", "duration_s", "tool_calls", "output_tokens", "cost_usd")
LIB = {"lexbor3": r"source/[\w/]+\.[ch]"}
PUNYCODE, UNICODE = "source/lexbor/punycode/punycode.c", "source/lexbor/unicode/unicode.c"
FIX = {"lexbor3": {PUNYCODE, UNICODE}}  # what upstream's three fixes touch
TIMED = re.compile(r"\btime\b|date \+%s|Measure-Command|perf_counter|timeit|hyperfine\s+(?!--help|-h|--version)|wz run\s+(?!--help|-h)|Stopwatch")
PROFILED = re.compile(r"cProfile|\bgprof\b|\s-pg\b|py-spy|\bperf (?:record|stat)|line_profiler|-m profile|pyinstrument|valgrind|gdb\b")
IN_CODE = re.compile(r"perf_counter|chrono::|clock\(\)|QueryPerformance|clock_gettime|gettimeofday")
BY_HAND = re.compile(r"(?:^|[\s;&|(])(?:\./)?bench(?:\.exe)?(?=\s|$|[;&|)])")  # the program run outside wz
MEMORY = re.compile(r"memory|RSS|peak|MiB|\bMB\b", re.I)


def edits(task, name, inp):
    """library files that a tool call changes"""
    if name in ("Edit", "Write", "MultiEdit"):
        path = inp.get("file_path", "").replace("\\", "/")
        m = re.search(r"(?:^|/)(" + LIB[task] + r")$", path)
        return {m.group(1)} if m else set()
    if name != "Bash":
        return set()
    cmd = inp.get("command", "").replace("\\", "/")
    out = set()
    for pat in (r">\s*(\S+)", r"\btee\s+(?:-a\s+)?(\S+)", r"\bsed -i\S*[^;|&\n]*?(\S+\.(?:py|[ch]))\b", r"\bcp\s+\S+\s+(\S+)", r"\bmv\s+\S+\s+(\S+)",
                r"open\(['\"](\S+?)['\"],\s*['\"]w"):
        for m in re.finditer(pat, cmd):
            f = re.search(r"(?:^|/)(" + LIB[task] + r")$", m.group(1).strip("'\""))
            if f:
                out.add(f.group(1))
    return out


def observe(task, path):
    """(usage, features) of one transcript; a command that changes a library file is not counted as observation before the change"""
    usage, final, first, timed, profiled = None, "", None, False, False
    taken_back, seen, results, by_hand, touched, timings = 0, [], {}, 0, set(), 0
    calls = []
    for line in open(path, encoding="utf-8", errors="replace"):
        try:
            ev = json.loads(line)
        except ValueError:
            continue
        if ev.get("type") == "result":
            final = ev.get("result") or ""
            m = ev.get("modelUsage") or {}
            usage = tuple(sum(x.get(k, 0) for x in m.values()) for k in
                          ("inputTokens", "cacheReadInputTokens", "cacheCreationInputTokens", "outputTokens"))
        m = ev.get("message")
        for b in m["content"] if isinstance(m, dict) and isinstance(m.get("content"), list) else []:
            if b.get("type") == "tool_use":
                calls.append((b["id"], b["name"], b["input"]))
            elif b.get("type") == "tool_result":
                c = b.get("content")
                results[b.get("tool_use_id")] = c if isinstance(c, str) else " ".join(x.get("text", "") for x in c or [] if isinstance(x, dict))
    for i, name, inp in calls:
        cmd = inp.get("command", "") if name == "Bash" else ""
        changed = edits(task, name, inp)
        touched |= changed
        timings += bool(TIMED.search(cmd)) and not changed
        if changed:
            pair = (inp.get("old_string"), inp.get("new_string"))
            taken_back += pair[0] is not None and (pair[1], pair[0]) in seen
            seen.append(pair)
            first = first or changed
        if first is not None and not changed and BY_HAND.search(cmd) and "wz run" not in cmd:
            by_hand += 1
        if not changed and first is None:
            timed |= bool(TIMED.search(cmd))
            profiled |= bool(PROFILED.search(cmd) or IN_CODE.search(cmd)) or ("wz run" in cmd and bool(re.search(r"^\s*hot\s", results.get(i, ""), re.M)))
    return usage, dict(timed=timed, profiled=profiled, first=first, memory=bool(MEMORY.search(final)), taken_back=taken_back > 0, by_hand=by_hand > 0,
                       punycode=PUNYCODE in touched, unicode=UNICODE in touched, timings=timings,
                       elsewhere=first is not None and not (first & FIX[task]))


def jobs(path):
    """rows of RESULTS.jobs: task, arm, trial, report line"""
    out = {}
    f = re.sub(r"\.csv$", ".jobs", path)
    for line in open(f).read().splitlines() if os.path.exists(f) else []:
        t, a, n, report = line.split(",", 3)
        out[t, a, n] = dict(re.findall(r"(\w+) (\d+)", report))
    return out


def slow_or_unended(path):
    """arm -> [transcripts without an end or with a call of 119 s or more (the limit of the agent's shell is 120 s) of a tool of the arms,
    all transcripts, transcripts with any call of 119 s or more]"""
    out = defaultdict(lambda: [set(), 0, set()])
    for f in glob.glob(re.sub(r"\.csv$", "", path) + ".transcripts/*.jsonl"):
        arm, started, ended, late, tool = os.path.basename(f).split("-")[1], {}, False, False, False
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
                    started[b["id"]] = t, b["input"].get("command", "")
                elif b.get("type") == "tool_result" and b.get("tool_use_id") in started:
                    t0, cmd = started[b["tool_use_id"]]
                    if t - t0 >= 119:
                        late, tool = True, tool or bool(re.search(r"\b(?:wz|hyperfine|peakmem)\b(?!-)", re.sub(r"wz-agent-\S+", "", cmd)))
        out[arm][1] += 1
        if tool or not ended:
            out[arm][0].add(os.path.basename(f))
        if late:
            out[arm][2].add(os.path.basename(f))
    return out


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    path = sys.argv[1]
    rows, n = list(csv.DictReader(open(path))), int(sys.argv[2]) if len(sys.argv) > 2 else 40
    for r in rows:
        r["context"] = sum(float(r[k]) for k in ("input_tokens", "cache_read", "cache_write"))
    tasks = TASKS

    def cell(t, a, m):
        return [float(r[m]) for r in rows if r["task"] == t and r["arm"] == a]

    def pairs(control, m, use=None):
        def of(t, a):
            return [float(r[m]) for r in rows if r["task"] == t and r["arm"] == a and (use is None or r in use)]
        return [(of(t, control), of(t, "wzrule")) for t in tasks]

    sizes = {(t, a): len(cell(t, a, PRIMARY)) for t in tasks for a in ARMS}
    print("runs", sizes)
    if any(v != n for v in sizes.values()):
        sys.exit("incomplete: no outcome is looked at")

    j, slow = jobs(path), slow_or_unended(path)
    stopped = {k for k, v in j.items() if v.get("timed_out") == "1"}
    alive = {a: sum(k[1] == a and v.get("alive") != "0" and k not in stopped for k, v in j.items()) for a in ARMS}
    missing = [r for r in rows if (r["task"], r["arm"], r["trial"]) not in j]
    left = open(re.sub(r"\.csv$", ".leftover", path)).read().split()[0]
    bad = {a: len(slow[a][0]) + alive[a] for a in ARMS}
    valid = left == "0" and not missing and all(bad[a] <= 5 and slow[a][1] == len(tasks) * n for a in ARMS)  # 3 of 48 in round 17
    print(f"validity: processes left {left}, runs without a job report {len(missing)}, stopped by the limit of time {sorted(stopped)}")
    print(f"  a tool of the arms slow, or without end {({a: len(slow[a][0]) for a in ARMS})}, process alive at the end {alive}, transcripts {({a: slow[a][1] for a in ARMS})}, any call of 119 s or more {({a: len(slow[a][2]) for a in ARMS})}",
          "-> valid" if valid else "-> INVALID, no claim")
    print("  peak memory of a run (MB):", {a: max(int(v["peak_mb"]) for k, v in j.items() if k[1] == a) for a in ARMS})

    passed = {a: sum(r["pass"] == "pass" for r in rows if r["arm"] == a) for a in ARMS}
    print(f"\npassed the judge, of {len(tasks) * n}: {passed}")
    _, shared = outside.sharing(path, own_tmp=True)
    tokens = ("input_tokens", "cache_read", "cache_write", "output_tokens")
    met = {a: [r for r in rows if r["arm"] == a and shared.get(tuple(int(r[k]) for k in tokens), ((), (), ()))[1]] for a in ARMS}
    others = {a: sum(bool(shared.get(tuple(int(r[k]) for k in tokens), ((), (), ()))[2]) for r in rows if r["arm"] == a) for a in ARMS}
    drive = {a: [r for r in rows if r["arm"] == a and j.get((r["task"], a, r["trial"]), {}).get("drive_met", "0") != "0"] for a in ARMS}
    apart = [r for r in rows if r not in drive[r["arm"]] and not any(shared.get(tuple(int(r[k]) for k in tokens), ((), (), ()))[1:3])]
    print(f"runs that named a temporary file that an earlier run had named {({a: len(v) for a, v in met.items()})}, another run's workspace {others}, changed older files in X:/tmp {({a: len(v) for a, v in drive.items()})}")
    open_gate, said = True, []
    for name, control, title in TESTS:
        ps = pairs(control, PRIMARY)
        p, e, (lo, hi) = r16.permutation(ps), r16.effect(ps), r16.ratio_interval(ps)
        few = any(len(x) < 2 for pair in pairs(control, PRIMARY, apart) for x in pair)
        q, f = (1.0, 0.0) if few else (r16.permutation(pairs(control, PRIMARY, apart)), r16.effect(pairs(control, PRIMARY, apart)))
        guard = passed["wzrule"] >= passed[control] - 4 and q < 0.05 and f * e > 0
        print(f"{name}: context of wzrule against {control}, pooled {e:+.1%}  [{lo:+.1%}, {hi:+.1%}]  p {p:.5f}  without the runs that shared {f:+.1%} p {q:.5f}  guard {'kept' if guard else 'NOT kept'}",
              "" if open_gate else " (not tested: A did not hold; the number only describes)")
        if open_gate:
            less, more = p < 0.05 and e < 0 and guard, p < 0.05 and e > 0
            said.append(f"{name}: wz needs {'less' if less else 'MORE' if more else 'no shown less'} context than {title}")
            open_gate = less
    print("\nwhat may be said (one C task with three fixes, this model):", "nothing, the round is invalid" if not valid else "; ".join(said))

    print("\nby task (means, described only)")
    for t in tasks:
        for m in (PRIMARY, *SECONDARY):
            print(f"  {t:9}{m:14}" + "  ".join(f"{a} {mean(cell(t, a, m)):9.4g}" for a in ARMS)
                  + "  wz against: " + "  ".join(f"{c} {mean(cell(t, 'wzrule', m)) / mean(cell(t, c, m)) - 1:+.0%}" for _, c, _ in TESTS))
        print(f"  {t:9}passed the judge  " + "  ".join(f"{a} {sum(r['pass'] == 'pass' for r in rows if r['task'] == t and r['arm'] == a)}/{n}" for a in ARMS))

    seen = defaultdict(list)
    keyed = {tuple(int(r[k]) for k in ("input_tokens", "cache_read", "cache_write", "output_tokens")): r for r in rows}
    for f in glob.glob(re.sub(r"\.csv$", "", path) + ".transcripts/*.jsonl"):
        t = os.path.basename(f).split("-")[0]
        usage, x = observe(t, f)
        if usage in keyed:
            seen[t, keyed[usage]["arm"]].append(x)
    print("\nbehaviour (rules fixed before the run; not corrected; runs with it)")
    for key, label in (("timed", "timed before the first change"), ("profiled", "function time before the first change"), ("memory", "memory in the final answer"),
                       ("elsewhere", "first change touches no file of upstream's fix"), ("taken_back", "an edit was taken back"),
                       ("first", "changed a library file"), ("by_hand", "the program run by hand after the first change"),
                       ("punycode", "changed punycode.c (two of the fixes)"), ("unicode", "changed unicode.c (one fix)")):
        for t in tasks:
            print(f"  {t:9}{label:48}" + "  ".join(f"{a} {sum(bool(x[key]) for x in seen[t, a]):2d}/{len(seen[t, a])}" for a in ARMS))
    for t in tasks:
        print(f"  {t:9}{'calls that time the program, mean':48}" + "  ".join(f"{a} {mean(x['timings'] for x in seen[t, a]) if seen[t, a] else 0:5.1f}" for a in ARMS))


if __name__ == "__main__":
    main()
