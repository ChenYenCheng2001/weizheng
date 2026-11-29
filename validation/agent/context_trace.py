#!/usr/bin/env python3
"""Trace where an agent run's context tokens come from, request by request.

  context_trace.py TRANSCRIPT...              totals per task and arm, and each arm against baseline
  context_trace.py --requests TRANSCRIPT...   also one line per API request

One request = one assistant message id. P = input + cache read + cache write of that request, so the
context of a run is C = sum(P) = N * P1 + carry: N requests times the first prefix (system prompt, tools,
task), plus everything requests appended, counted once for each later request that re-sends it. Names
must look like `<task>-<arm>-*.jsonl` or `wz-agent-<task>-<arm>.*/.transcript.jsonl`."""
import json
import re
import sys
from collections import defaultdict
from statistics import mean

KEYS = ("input_tokens", "cache_read_input_tokens", "cache_creation_input_tokens")


def load(path):
    reqs, index, seen, total = [], {}, set(), 0
    for line in open(path, encoding="utf-8", errors="replace"):
        try:
            ev = json.loads(line)
        except ValueError:
            continue
        msg = ev.get("message", {})
        if ev.get("type") == "assistant" and msg.get("model") != "<synthetic>" and not ev.get("parent_tool_use_id"):
            if msg["id"] not in index:
                index[msg["id"]] = len(reqs)
                reqs.append({"P": sum(msg["usage"].get(k, 0) or 0 for k in KEYS), "calls": []})
            for b in msg["content"]:
                if b.get("type") == "tool_use" and b["id"] not in seen:
                    seen.add(b["id"])
                    text = b["input"].get("command") or b["input"].get("file_path") or json.dumps(b["input"])
                    reqs[index[msg["id"]]]["calls"].append((b["name"].replace("mcp__", ""), text))
        elif ev.get("type") == "result":
            total += sum(ev.get("usage", {}).get(k, 0) or 0 for k in KEYS)
    return reqs, total


def trace(path):
    name = re.search(r"(?:wz-agent-)?([a-z]+)-(baseline|wz[a-z]*)[-.]", path.replace("\\", "/").split("wz-agent-")[-1]
                     if "wz-agent-" in path else re.split(r"[\\/]", path)[-1])
    reqs, total = load(path)
    if not name or not reqs:
        return None
    n, p1 = len(reqs), reqs[0]["P"]
    carry = defaultdict(int)
    for i, q in enumerate(reqs[:-1]):
        q["added"] = reqs[i + 1]["P"] - q["P"]
        kind = "+".join(sorted({c[0] for c in q["calls"]})) or "no call"
        carry[kind] += q["added"] * (n - 1 - i)  # re-sent by every later request
    c = sum(q["P"] for q in reqs)
    return {"path": path, "task": name[1], "arm": name[2], "reqs": reqs, "N": n, "P1": p1, "C": c, "carry": carry,
            "calls": sum(len(q["calls"]) for q in reqs), "reconciles": c == total}


def main():
    args = sys.argv[1:]
    verbose = "--requests" in args
    runs = [r for r in (trace(a) for a in args if a != "--requests") if r]
    bad = [r["path"] for r in runs if not r["reconciles"]]
    print(f"{len(runs)} runs; per-request sum differs from the reported usage in {len(bad)}")
    for p in bad:
        print("  ! " + p)
    if verbose:
        for r in runs:
            print(f"\n{r['task']}/{r['arm']} N={r['N']} C={r['C']}  {r['path']}")
            for i, q in enumerate(r["reqs"], 1):
                calls = " || ".join(f"{n} {t[:90]!r}" for n, t in q["calls"]) or "(no call)"
                print(f"  {i:2} P={q['P']} +{q.get('added', 0)}  {calls}")
    groups = defaultdict(list)
    for r in runs:
        groups[r["task"], r["arm"]].append(r)
    for (task, arm), g in sorted(groups.items()):
        n, p1, c = (mean(r[k] for r in g) for k in ("N", "P1", "C"))
        print(f"\n{task}/{arm} n={len(g)}: requests {n:.1f}, tool calls {mean(r['calls'] for r in g):.1f}, "
              f"first prefix {p1:.0f}, context {c:.0f} ({mean(r['N'] * r['P1'] / r['C'] for r in g):.0%} prefix)")
        kinds = {k for r in g for k in r["carry"]}
        for k in sorted(kinds, key=lambda k: -mean(r["carry"].get(k, 0) for r in g))[:8]:
            print(f"    carry {mean(r['carry'].get(k, 0) for r in g):8.0f}  {k}")
        base = groups.get((task, "baseline"))
        if base and arm != "baseline":
            bn, bp, bc = (mean(r[k] for r in base) for k in ("N", "P1", "C"))
            extra, prefix = (n - bn) * bp, n * (p1 - bp)
            print(f"  vs baseline: context {c - bc:+.0f} ({c / bc - 1:+.0%}) = requests {extra:+.0f} "
                  f"({n - bn:+.1f}) + prefix {prefix:+.0f} + carry {c - bc - extra - prefix:+.0f}")


main()
