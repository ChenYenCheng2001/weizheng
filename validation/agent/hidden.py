#!/usr/bin/env python3
"""Is the program an agent left behind still right on inputs it was not asked to run? Standard library, g++.

  hidden.py RESULTS.csv WORK_DIR     rebuilds the final source of every run and compares it with the task's original
The judge (check.sh) runs one input. An agent that trusts a tool's "identical" may check fewer inputs itself; this says
whether that cost correctness. One line per run on stdout (CSV), a summary per task and arm on stderr.
A run belongs to WORK_DIR/wz-agent-<task>-<arm>.<suffix>, the suffix of its transcript, or to WORK_DIR/*/wz-agent-<task>-<arm>.<suffix>."""
import csv
import glob
import json
import os
import re
import subprocess
import sys
import tempfile

TASKS = {"pipeline": ("*.cpp", (0, 1, 2, 7, 8, 9, 100, 1000, 5000, 20000), 0.0),
         "hotspot": ("scan.cpp", (0, 1, 2, 7, 996, 997, 1000, 5000, 20000), 0.0),
         "matmul": ("mm.cpp", (1, 2, 3, 5, 17, 64, 100, 255, 257, 512), 1e-3)}
here = os.path.dirname(os.path.abspath(__file__))


def same(a, b, tolerance):
    if tolerance == 0:
        return a == b
    x, y = (re.search(r"checksum ([-+.\deE]+)", t) for t in (a, b))
    if not x or not y:
        return False
    p, q = float(x[1]), float(y[1])
    return p == q or abs(p - q) <= tolerance * abs(p)


def build(source, name, tmp):
    exe = os.path.join(tmp, name + ".exe")
    files = sorted(glob.glob(source)) if "*" in source else [source]
    return exe if subprocess.run(["g++", "-O2", "-o", exe, *files], capture_output=True).returncode == 0 else None


def run(exe, n):
    try:
        r = subprocess.run([exe, str(n)], capture_output=True, timeout=60)
    except subprocess.TimeoutExpired:
        return "timeout"
    return r.stdout.decode(errors="replace") if r.returncode == 0 else f"exit {r.returncode}"


def main():
    results, work = sys.argv[1], sys.argv[2]
    tmp = tempfile.mkdtemp()
    reference = {}
    for task, (source, inputs, _) in TASKS.items():
        exe = build(os.path.join(here, "tasks", task, source), "orig_" + task, tmp)
        reference[task] = {n: run(exe, n) for n in inputs}
    wanted = {tuple(int(r[k]) for k in ("input_tokens", "cache_read", "cache_write", "output_tokens")): r
              for r in csv.DictReader(open(results))}
    out = csv.writer(sys.stdout, lineterminator="\n")
    out.writerow(["task", "arm", "trial", "right", "inputs", "wrong"])
    groups = {}
    for f in sorted(glob.glob(re.sub(r"\.csv$", "", results) + ".transcripts/*.jsonl")):
        task, arm, suffix = re.match(r"(matmul|hotspot|pipeline)-(.+)-(\w+)\.jsonl$", os.path.basename(f)).groups()
        usage = None
        for line in open(f, encoding="utf-8", errors="replace"):
            try:
                ev = json.loads(line)
            except ValueError:
                continue
            if ev.get("type") == "result":
                m = ev.get("modelUsage") or {}
                usage = tuple(sum(x.get(k, 0) for x in m.values()) for k in
                              ("inputTokens", "cacheReadInputTokens", "cacheCreationInputTokens", "outputTokens"))
        row = wanted.get(usage)
        if not row:
            continue
        source, inputs, tolerance = TASKS[task]
        ws = os.path.join(work, f"wz-agent-{task}-{arm}.{suffix}")
        if not os.path.isdir(ws):  # from round 17 on, finished workspaces sit in a parent folder of their own
            ws = next(iter(glob.glob(os.path.join(glob.escape(work), "*", f"wz-agent-{task}-{arm}.{suffix}"))), ws)
        exe = build(os.path.join(ws, source), f"{task}_{arm}_{suffix}", tmp)
        wrong = [n for n in inputs if not exe or not same(reference[task][n], run(exe, n), tolerance)]
        out.writerow([task, arm, row["trial"], len(inputs) - len(wrong), len(inputs), " ".join(map(str, wrong))])
        groups.setdefault((task, arm), []).append(len(wrong))
    for (task, arm), w in sorted(groups.items()):
        print(f"{task}/{arm} n={len(w)} right on all hidden inputs: {sum(x == 0 for x in w)}/{len(w)}", file=sys.stderr)


if __name__ == "__main__":
    main()
