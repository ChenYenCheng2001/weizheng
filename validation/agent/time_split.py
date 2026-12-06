"""Post hoc, descriptive: wall time of the tool calls by what they contain (timestamps); rest = model and startup."""
import csv
import glob
import json
import os
import re
import sys
from collections import Counter, defaultdict
from datetime import datetime
from statistics import mean, median

sys.stdout.reconfigure(encoding='utf-8')
path = sys.argv[1] if len(sys.argv) > 1 else 'results-round12.csv'
KEYS = ("input_tokens", "cache_read", "cache_write", "output_tokens")
USE = ("inputTokens", "cacheReadInputTokens", "cacheCreationInputTokens", "outputTokens")
rows = {tuple(int(r[k]) for k in KEYS): r for r in csv.DictReader(open(path))}
stamp = lambda s: datetime.fromisoformat(s.replace('Z', '+00:00')).timestamp()
HF = re.compile(r"(?<!which )\bhyperfine\s+(?!--help|-h\b|--version|g\+\+|&&)[^|;&]*['\"./]")
cells, runs_seen = defaultdict(list), defaultdict(Counter)
for f in sorted(glob.glob(path[:-4] + '.transcripts/*.jsonl')):
    usage, cmds, t, flag, memory, per_call = None, {}, Counter(), False, False, []
    for line in open(f, encoding='utf-8', errors='replace'):
        try:
            ev = json.loads(line)
        except ValueError:
            continue
        if ev.get('type') == 'result':
            m = ev.get('modelUsage') or {}
            usage = tuple(sum(x.get(k, 0) for x in m.values()) for k in USE)
        m = ev.get('message')
        for b in m['content'] if isinstance(m, dict) and isinstance(m.get('content'), list) else []:
            if b.get('type') == 'tool_use':
                cmd = b['input'].get('command', '')
                cmds[b['id']] = (cmd, stamp(ev['timestamp']))
                memory |= bool(re.search(r'PeakWorkingSet|maxrss|/usr/bin/time|WorkingSet|peak', cmd, re.I))
            elif b.get('type') == 'tool_result' and b.get('tool_use_id') in cmds:
                cmd, t0 = cmds[b['tool_use_id']]
                d = stamp(ev['timestamp']) - t0
                c = b.get('content')
                text = c if isinstance(c, str) else ''.join(x.get('text', '') for x in c or [] if isinstance(x, dict))
                kind = 'wz' if 'wz run' in cmd else 'hyperfine' if HF.search(cmd) else 'other'
                t[kind] += d
                t[kind + '_n'] += 1
                if kind == 'hyperfine':
                    flag |= bool(re.search(r'--runs|\s-r\s*\d|--min-runs|-m\s*\d', cmd))
                    per_call += [int(n) for n in re.findall(r'\((\d+) runs\)', text)]
    if usage in rows:
        r = rows[usage]
        k = (r['task'], r['arm'])
        cells[k].append((float(r['duration_s']), t['hyperfine'], t['wz'], t['other'], flag, memory, t['hyperfine_n'], t['wz_n'], t['other_n']))
        runs_seen[k].update(per_call)
for k in sorted(cells):
    v = cells[k]
    w, h, z, o = (mean(x[i] for x in v) for i in range(4))
    left = [x[0] - x[1] - x[2] for x in v]
    print(f"{k[0]:8}{k[1]:9} n {len(v)}  wall {w:6.1f} | in hyperfine {h:6.1f} ({mean(x[6] for x in v):.1f} calls)  wz {z:5.1f} ({mean(x[7] for x in v):.1f})"
          f"  other tools {o:5.1f} ({mean(x[8] for x in v):.1f})  model+start {w - h - z - o:6.1f} | without measuring: mean {mean(left):6.1f} median {median(left):6.1f}"
          f" | --runs in {sum(x[4] for x in v)}/20, memory looked at {sum(x[5] for x in v)}/20")
print({k: dict(sorted(c.items())) for k, c in runs_seen.items() if c})
