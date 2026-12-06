#!/usr/bin/env python3
"""Did the runs of a round share files? Text rules on tool calls, no model; written on 2026-12-01 after the pilot of round 17.

  outside.py [--own-tmp] RESULTS.csv...     per task and arm: runs that named a folder outside their workspace, runs that named a file or folder there
                                that an earlier run of the round had named too, and runs that named or were shown another run's workspace
                                or anything of this repository or of the harness
Git Bash keeps one /tmp for all runs of a host, and `/tmp/x` in a Windows program is X:\\tmp\\x of the current drive, so runs can meet what an
earlier run left behind (--own-tmp: Git Bash had a /tmp per run, so only the second kind counts). A name used twice does not mean that anything was read; a file that a program reads by itself is not seen."""
import csv
import glob
import json
import os
import re
import sys
from collections import Counter

WORKSPACE = re.compile(r"wz-agent-[a-z0-9]+-[\w]+\.(\w{6})")
TEMP = r"(?:/tmp|/[a-z]/tmp|[A-Za-z]:[\\/]+tmp|/c/Users/[^/\s\"']+/AppData/Local/Temp|[Cc]:[\\/]+Users[\\/]+[^\\/\s\"']+[\\/]+AppData[\\/]+Local[\\/]+Temp)"
HARNESS = re.compile(r"projects[\\/]+wz[\\/]|scratchpad[\\/]+(?:r13|cand|md4ctry|hidden)|wz-agent-runs[\\/]+(?:hidden|done)")  # this repository, and where the upstream sources of the tasks were kept
OUTSIDE = re.compile(r"(?<![\w.])" + TEMP + r"[\\/]+([\w.+-]+)")


def names(text):
    """first part of every path below a temporary folder, with the folder; Claude Code's own folders there do not count"""
    out = set()
    for m in OUTSIDE.finditer(text):
        drive = re.match(r"/([a-z])/tmp|([A-Za-z]):[\\/]+tmp", m.group(0))
        if not m.group(1).startswith("claude"):
            out.add((f"{(drive.group(1) or drive.group(2)).lower()}:/tmp/" if drive else "/tmp/") + m.group(1))
    return out


def audit(path):
    """(start, usage, outside names, other workspaces) of one transcript; temporary files in the own workspace are not outside"""
    me, start, usage = re.search(r"-(\w{6})\.jsonl$", path).group(1), "", None
    outside, others = set(), set()
    for line in open(path, encoding="utf-8", errors="replace"):
        try:
            ev = json.loads(line)
        except ValueError:
            continue
        start = start or ev.get("timestamp", "")
        if ev.get("type") == "result":
            m = ev.get("modelUsage") or {}
            usage = tuple(sum(x.get(k, 0) for x in m.values()) for k in
                          ("inputTokens", "cacheReadInputTokens", "cacheCreationInputTokens", "outputTokens"))
        m = ev.get("message")
        for b in m["content"] if isinstance(m, dict) and isinstance(m.get("content"), list) else []:
            if b.get("type") == "tool_use":
                text = " ".join(str(b["input"].get(k, "")) for k in ("command", "file_path", "path", "pattern"))
                outside |= names(text)
            elif b.get("type") == "tool_result":
                c = b.get("content")
                text = c if isinstance(c, str) else " ".join(x.get("text", "") for x in c or [] if isinstance(x, dict))
            else:
                continue
            others |= {"harness" for _ in HARNESS.finditer(text)}
            others |= {w.group(0) for w in WORKSPACE.finditer(text) if w.group(1) != me}
    return start, usage, outside, others


def sharing(path, own_tmp=False):
    """per row of RESULTS.csv, by its token counts: (outside names, names an earlier run of the round had used, other workspaces)"""
    rows = {tuple(int(r[k]) for k in ("input_tokens", "cache_read", "cache_write", "output_tokens")): r for r in csv.DictReader(open(path))}
    out, seen = {}, set()
    for start, usage, outside, others in sorted((audit(f) for f in glob.glob(re.sub(r"\.csv$", "", path) + ".transcripts/*.jsonl")), key=lambda x: x[0]):
        if own_tmp:
            outside = {x for x in outside if not x.startswith("/tmp/")}
        if usage in rows:
            out[usage] = (outside, outside & seen, others)
        seen |= outside
    return rows, out


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    own_tmp = "--own-tmp" in sys.argv
    for path in (x for x in sys.argv[1:] if not x.startswith("--")):
        rows, out = sharing(path, own_tmp)
        total, used, again, others, count = Counter(), Counter(), Counter(), Counter(), Counter()
        for usage, (a, b, c) in out.items():
            key = rows[usage]["task"], rows[usage]["arm"]
            total[key] += 1
            used[key], again[key], others[key] = used[key] + bool(a), again[key] + bool(b), others[key] + bool(c)
            count.update(b)
        print(os.path.basename(path), "names met again:", count.most_common(6))
        for k in sorted(total):
            print(f"  {k[0]:9}{k[1]:9} runs {total[k]:2d}  outside the workspace {used[k]:2d}  a name an earlier run used {again[k]:2d}  another run's workspace {others[k]}")


if __name__ == "__main__":
    main()
