#!/usr/bin/env python3
"""Round 12, post hoc: do the wall-time differences rest on a few long tool calls? Run in validation/agent. Standard library.

Two looks, neither planned: the same permutation test on ranks (a single long run cannot carry it), and on times from which the
tool calls of 60 s or more are taken out, in every arm."""
import csv
import glob
import json
import random
import sys
from datetime import datetime
from statistics import mean, median

PATH, USAGE = "results-round12.csv", ("input_tokens", "cache_read", "cache_write", "output_tokens")
NAMES = ("inputTokens", "cacheReadInputTokens", "cacheCreationInputTokens", "outputTokens")


def stamp(s):
    return datetime.fromisoformat(s.replace("Z", "+00:00")).timestamp()


def permutation(a, b, draws=200_000):
    r = random.Random(12)
    z, n, total = a + b, len(a), sum(a) + sum(b)
    seen, hit = abs(mean(a) - mean(b)), 0
    for _ in range(draws):
        s = sum(r.sample(z, n))
        hit += abs(s / n - (total - s) / len(b)) >= seen - 1e-9 * max(1, seen)
    return (hit + 1) / (draws + 1)


def ranks(a, b):
    order = sorted(range(len(a) + len(b)), key=(a + b).__getitem__)
    z, out, i = a + b, [0.0] * len(order), 0
    while i < len(order):
        j = i
        while j + 1 < len(order) and z[order[j + 1]] == z[order[i]]:
            j += 1
        for k in range(i, j + 1):
            out[order[k]] = (i + j) / 2
        i = j + 1
    return out[:len(a)], out[len(a):]


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    rows = {tuple(int(r[k]) for k in USAGE): r for r in csv.DictReader(open(PATH))}
    for f in glob.glob(PATH[:-4] + ".transcripts/*.jsonl"):
        usage, started, late = None, {}, 0.0
        for line in open(f, encoding="utf-8", errors="replace"):
            try:
                ev = json.loads(line)
            except ValueError:
                continue
            if ev.get("type") == "result":
                used = ev.get("modelUsage") or {}
                usage = tuple(sum(x.get(k, 0) for x in used.values()) for k in NAMES)
            m = ev.get("message")
            for b in m["content"] if isinstance(m, dict) and isinstance(m.get("content"), list) else []:
                if b.get("type") == "tool_use" and ev.get("timestamp"):
                    started[b["id"]] = stamp(ev["timestamp"])
                elif b.get("type") == "tool_result" and b.get("tool_use_id") in started and ev.get("timestamp"):
                    d = stamp(ev["timestamp"]) - started[b["tool_use_id"]]
                    late += d if d >= 60 else 0
        rows[usage]["late"] = late
    assert all("late" in r for r in rows.values())
    for task in ("matmul", "hotspot"):
        for one in ("baseline", "hf"):
            full, cut = [], []
            for arm in (one, "wz040"):
                own = [r for r in rows.values() if r["task"] == task and r["arm"] == arm]
                full.append([float(r["duration_s"]) for r in own])
                cut.append([float(r["duration_s"]) - r["late"] for r in own])
            a, b = full
            c, d = cut
            print(f"{task:8}wz040 against {one:9} as planned {mean(a):6.1f} -> {mean(b):5.1f} p {permutation(a, b):.5f} | medians {median(a):.0f} -> {median(b):.0f}"
                  f" | on ranks p {permutation(*ranks(a, b)):.5f} | without calls of 60 s or more {mean(c):.1f} -> {mean(d):.1f} ({mean(d) / mean(c) - 1:+.0%}) p {permutation(c, d):.5f}")


main()
