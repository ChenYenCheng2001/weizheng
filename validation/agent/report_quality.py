#!/usr/bin/env python3
"""Score the final message of agent runs against fixed rules (PREREG-round9.md). Text rules, no model.

  report_quality.py RESULTS.csv            one line per run (CSV) on stdout, summary per task and arm on stderr
The transcript of a row is RESULTS.transcripts/<task>-<arm>-*.jsonl, matched by its token counts."""
import csv
import glob
import json
import re
import sys
from statistics import mean

NUM = r"(\d+(?:[.,]\d+)?)"
UNIT = {"s": 1.0, "sec": 1.0, "secs": 1.0, "second": 1.0, "seconds": 1.0, "ms": 1e-3, "millisecond": 1e-3, "milliseconds": 1e-3}


def final_message(path):
    text, usage = "", None
    for line in open(path, encoding="utf-8", errors="replace"):
        try:
            ev = json.loads(line)
        except ValueError:
            continue
        if ev.get("type") == "assistant":
            parts = [b["text"] for b in ev["message"]["content"] if b.get("type") == "text"]
            if parts:
                text = "\n".join(parts)
        elif ev.get("type") == "result":
            text = ev.get("result") or text
            m = ev.get("modelUsage") or {}
            usage = tuple(sum(x.get(k, 0) for x in m.values())
                          for k in ("inputTokens", "cacheReadInputTokens", "cacheCreationInputTokens", "outputTokens"))
    return text, usage


def speedups(t):
    found = [float(x.replace(",", ".")) for x in re.findall(NUM + r"\s*(?:x|×|X|times|-fold|倍)(?![\w])", t)]
    times = [(float(v.replace(",", ".")) * UNIT[u.lower()]) for v, u in
             re.findall(NUM + r"\s*(s|ms|secs?|seconds?|milliseconds?)\b", t, re.I)]
    if not found and len(times) >= 2 and min(times) > 0:
        found.append(max(times) / min(times))
    found += [1 / (1 - float(x.replace(",", ".")) / 100) for x in re.findall(NUM + r"\s*%\s*(?:faster|less time|reduction|lower)", t)
              if float(x.replace(",", ".")) < 100]
    return [x for x in found if x > 1.2]


def score(text, judged):
    t = text.lower()
    s = speedups(text)
    items = {
        "speedup": bool(s),
        "speedup_correct": any(abs(x / judged - 1) <= 0.30 for x in s) if judged else False,
        "memory": bool(re.search(r"(rss|memory|peak)[^\n]{0,80}\d|\d[^\n]{0,40}(mib|mb|kib|kb)\b|memory[^\n]{0,40}not (measured|observed)", t)),
        "output": bool(re.search(r"(identical|unchanged|same|match\w*|byte-for-byte|within)[^\n]{0,60}(output|stdout|checksum|report|line|tolerance)|"
                                 r"(output|stdout|checksum|printed line)[^\n]{0,60}(identical|unchanged|same|match\w*|within)", t)),
        "spread": bool(re.search(r"±|\+/-|std|stddev|variation|noise|spread|(\b(three|five|3|5|10)\b|[x×]\s?\d)\s*(runs?|repetitions?|repeats?|trials?|times)|"
                                 r"(median|mean|average|best) of|repeat", t)),
        "not_observed": bool(re.search(r"not (measured|observed|checked|profiled|tested|verified)|unknown|unmeasured|could not measure|"
                                       r"did(n't| not) (measure|check|test|profile)|limit(ation)?s?\b|only measured|unsupported", t)),
    }
    return items


def main():
    path = sys.argv[1]
    rows = list(csv.DictReader(open(path)))
    files = {}
    for f in glob.glob(re.sub(r"\.csv$", "", path) + ".transcripts/*.jsonl"):
        text, usage = final_message(f)
        files[usage] = (f, text)
    out = csv.writer(sys.stdout, lineterminator="\n")
    names = ["speedup", "speedup_correct", "memory", "output", "spread", "not_observed"]
    out.writerow(["task", "arm", "trial", *names, "items", "chars"])
    groups = {}
    for r in rows:
        key = tuple(int(r[k]) for k in ("input_tokens", "cache_read", "cache_write", "output_tokens"))
        if key not in files:
            print("no transcript for", r["task"], r["arm"], r["trial"], file=sys.stderr)
            continue
        text = files[key][1]
        s = score(text, float(r["speedup"] or 0))
        n = sum(v for k, v in s.items() if k != "speedup_correct")  # against wz's own clock: listed, not counted
        out.writerow([r["task"], r["arm"], r["trial"], *[int(s[k]) for k in names], n, len(text)])
        groups.setdefault((r["task"], r["arm"]), []).append((s, n, len(text)))
    for (task, arm), g in sorted(groups.items()):
        print(f"{task}/{arm} n={len(g)} " + " ".join(f"{k} {mean(x[0][k] for x in g):.0%}" for k in names) +
              f" | items {mean(x[1] for x in g):.2f} of 5, {mean(x[2] for x in g):.0f} characters", file=sys.stderr)


main()
