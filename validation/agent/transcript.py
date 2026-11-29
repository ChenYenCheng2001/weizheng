#!/usr/bin/env python3
"""Summarize a Claude Code stream-json transcript as one CSV fragment, then the API request count:
input_tokens,cache_read,cache_write,output_tokens,tool_calls,wz_calls,turns,cost_usd api_requests

A session can resume several times (e.g. after background tasks) and emits one `result` per segment.
num_turns is per segment (summed here); it equals tool calls + segments, so it does not count API
requests. modelUsage and total_cost_usd are cumulative over the session (last one wins)."""
import json
import re
import sys

tools = wz = turns = 0
usage = {"input_tokens": 0, "cache_read_input_tokens": 0, "cache_creation_input_tokens": 0, "output_tokens": 0}
model_usage = {}
cost = 0.0
seen = set()
requests = set()
for line in open(sys.argv[1], encoding="utf-8", errors="replace"):
    try:
        ev = json.loads(line)
    except ValueError:
        continue
    if ev.get("type") == "assistant":
        msg = ev.get("message", {})
        if msg.get("model") != "<synthetic>":
            requests.add(msg.get("id"))
        for block in msg.get("content", []):
            if block.get("type") == "tool_use" and block.get("id") not in seen:
                seen.add(block.get("id"))
                tools += 1
                cmd = str(block.get("input", {}).get("command", "")) if block.get("name") == "Bash" else ""
                wz += block.get("name", "").startswith("mcp__wz__") or bool(re.search(r"(^|[\s/])wz(\.exe)? run\b", cmd))
    elif ev.get("type") == "result":
        for k in usage:
            usage[k] += ev.get("usage", {}).get(k, 0) or 0
        model_usage = ev.get("modelUsage") or model_usage
        turns += ev.get("num_turns", 0) or 0
        cost = max(cost, ev.get("total_cost_usd", 0) or 0)
if model_usage:  # every model of the session; equals `usage` in all 52 runs without subagents (rounds 1-5)
    names = ("inputTokens", "cacheReadInputTokens", "cacheCreationInputTokens", "outputTokens")
    usage = {k: sum(m.get(n, 0) for m in model_usage.values()) for k, n in zip(usage, names)}
fragment = ",".join(str(x) for x in (
    usage["input_tokens"], usage["cache_read_input_tokens"], usage["cache_creation_input_tokens"],
    usage["output_tokens"], tools, wz, turns, round(cost, 4)))
print(fragment, len(requests))
