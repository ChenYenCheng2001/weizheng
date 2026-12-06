#!/usr/bin/env python3
"""Did anything in the harness or in an arm's rules break? Tool calls that took long, and runs that never ended. No outcome is used.

  health.py RESULTS.csv [SECONDS]     a call is long from SECONDS on (default 60)
Written after round 13, whose hyperfine rules held a command that never ends when the program is not found."""
import glob
import json
import os
import re
import sys
from collections import Counter
from datetime import datetime


def stamp(s):
    return datetime.fromisoformat(s.replace("Z", "+00:00")).timestamp()


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    path, limit = sys.argv[1], float(sys.argv[2]) if len(sys.argv) > 2 else 60
    runs, calls, long_calls, long_runs, spent, unended, shown = (Counter() for _ in range(7))
    for f in sorted(glob.glob(re.sub(r"\.csv$", "", path) + ".transcripts/*.jsonl")):
        key = re.match(r"(matmul|hotspot|pipeline|sqlparse|markdown|cjson|md4c|lexbor)-(.+)-\w+\.jsonl$", os.path.basename(f)).groups()
        started, ended, seconds = {}, False, []
        for line in open(f, encoding="utf-8", errors="replace"):
            try:
                ev = json.loads(line)
            except ValueError:
                continue
            ended |= ev.get("type") == "result"
            m = ev.get("message")
            for b in m["content"] if isinstance(m, dict) and isinstance(m.get("content"), list) else []:
                if b.get("type") == "tool_use" and ev.get("timestamp"):
                    started[b["id"]] = (b["input"].get("command", ""), stamp(ev["timestamp"]))
                elif b.get("type") == "tool_result" and b.get("tool_use_id") in started and ev.get("timestamp"):
                    cmd, t0 = started.pop(b["tool_use_id"])
                    seconds.append((stamp(ev["timestamp"]) - t0, cmd))
        runs[key] += 1
        calls[key] += len(seconds)
        late = [(d, c) for d, c in seconds if d >= limit]
        long_calls[key] += len(late)
        long_runs[key] += bool(late) or not ended
        spent[key] += sum(d for d, _ in late)
        unended[key] += not ended
        for d, c in late:
            shown[key, re.sub(r"\s+", " ", c)[-170:]] = d
    for k in sorted(runs):
        print(f"{k[0]:8}{k[1]:10} runs {runs[k]:3}  calls {calls[k]:4}  calls of {limit:.0f} s or more {long_calls[k]:3} ({spent[k]:.0f} s)"
              f"  runs with one or without an end {long_runs[k]:3}  runs without an end {unended[k]}")
    for (key, cmd), d in sorted(shown.items(), key=lambda x: -x[1])[:12]:
        print(f"  {d:5.0f} s  {'/'.join(key)}  …{cmd}")


main()
