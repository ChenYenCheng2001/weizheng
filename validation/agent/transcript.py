#!/usr/bin/env python3
"""Summarize a Claude Code stream-json transcript as one CSV fragment:
input_tokens,cache_read,cache_write,output_tokens,tool_calls,wz_calls,turns,cost_usd

A session can resume several times (e.g. after background tasks) and emits one `result` per
segment: usage and num_turns are per segment (summed here), total_cost_usd is cumulative (max)."""
import json
import sys

tools = wz = turns = 0
usage = {"input_tokens": 0, "cache_read_input_tokens": 0, "cache_creation_input_tokens": 0, "output_tokens": 0}
cost = 0.0
seen = set()
for line in open(sys.argv[1], encoding="utf-8", errors="replace"):
    try:
        ev = json.loads(line)
    except ValueError:
        continue
    if ev.get("type") == "assistant":
        for block in ev.get("message", {}).get("content", []):
            if block.get("type") == "tool_use" and block.get("id") not in seen:
                seen.add(block.get("id"))
                tools += 1
                wz += block.get("name", "").startswith("mcp__wz__")
    elif ev.get("type") == "result":
        for k in usage:
            usage[k] += ev.get("usage", {}).get(k, 0) or 0
        turns += ev.get("num_turns", 0) or 0
        cost = max(cost, ev.get("total_cost_usd", 0) or 0)
print(",".join(str(x) for x in (
    usage["input_tokens"], usage["cache_read_input_tokens"], usage["cache_creation_input_tokens"],
    usage["output_tokens"], tools, wz, turns, round(cost, 4))))
