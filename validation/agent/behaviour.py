#!/usr/bin/env python3
"""What the agents did besides the edit: how they measured and what they verified. Text rules on tool calls, no model.

  behaviour.py RESULTS.csv     mean per run, and the share of runs with at least one, per task and arm
The rules were fixed on 2026-11-30 (before round 12) on the transcripts of rounds 10 and 11."""
import csv
import glob
import json
import re
import sys
from collections import Counter
from statistics import mean

KINDS = ("requests", "tools", "edits", "help", "wz run", "wz other", "hyperfine", "timer", "other input", "output compared")


def features(path):
    c, requests = Counter(), set()
    usage = None
    for line in open(path, encoding="utf-8", errors="replace"):
        try:
            ev = json.loads(line)
        except ValueError:
            continue
        if ev.get("type") == "result":
            m = ev.get("modelUsage") or {}
            usage = tuple(sum(x.get(k, 0) for x in m.values()) for k in
                          ("inputTokens", "cacheReadInputTokens", "cacheCreationInputTokens", "outputTokens"))
        m = ev.get("message")
        blocks = m.get("content") if isinstance(m, dict) else None
        for b in blocks if isinstance(blocks, list) else []:
            if b.get("type") != "tool_use":
                continue
            cmd = b["input"].get("command", "") if b["name"] == "Bash" else ""
            requests.add(m.get("id"))
            measured = "wz run" in cmd or "hyperfine" in cmd
            c["tools"] += 1
            c["edits"] += b["name"] in ("Edit", "Write")
            c["help"] += bool(re.search(r"(wz|hyperfine)\s+(--help|-h|help|run --help)", cmd))
            c["wz run"] += "wz run" in cmd
            c["wz other"] += bool(re.search(r"\bwz (query|diff|collect|mcp)", cmd))
            c["hyperfine"] += bool(re.search(r"\bhyperfine\s+(?!--help|-h)", cmd))
            c["timer"] += bool(re.search(r"\btime\b|date \+%s|Measure-Command|perf_counter", cmd)) and not measured
            c["other input"] += bool(re.search(r"for \w+ in ", cmd) and re.search(r"\b\d{3,}\b", cmd)) and not measured
            c["output compared"] += bool(re.search(r"\b(cmp|diff)\b.*(txt|out|orig|old|new)", cmd))
    c["requests"] = len(requests)
    return usage, c


def main():
    path = sys.argv[1]
    rows = {tuple(int(r[k]) for k in ("input_tokens", "cache_read", "cache_write", "output_tokens")): r for r in csv.DictReader(open(path))}
    groups = {}
    for f in glob.glob(re.sub(r"\.csv$", "", path) + ".transcripts/*.jsonl"):
        usage, c = features(f)
        if usage in rows:
            groups.setdefault((rows[usage]["task"], rows[usage]["arm"]), []).append(c)
    arms = list(dict.fromkeys(a for _, a in sorted(groups)))
    for task in sorted({t for t, _ in groups}):
        print(task)
        for k in KINDS:
            print(f"  {k:16}" + "  ".join(f"{a} {mean(x[k] for x in groups[task, a]):4.1f} ({sum(x[k] > 0 for x in groups[task, a])}/{len(groups[task, a])})"
                                          for a in arms))


if __name__ == "__main__":
    main()
