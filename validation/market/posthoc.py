"""Decided after the run, uncorrected: what wz finds by wall time alone, and whether the extra memory was real."""
import json, math, os, statistics as st, sys

HERE = os.path.dirname(os.path.abspath(__file__))
R = [json.loads(x) for x in open(sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, 'raw.jsonl'), encoding='utf-8')][1:]
OTHERS = ['hf-def', 'hf-10', 'pyperf-def', 'pyperf-10', 'asv-def', 'naive-1', 'naive-3']
rows = lambda a, k, p=None: [r for r in R if r['arm'] == a and r['kind'] == k and (p is None or r['prog'] == p)]


def fisher(a, n, b, m):
    k, N = a + b, n + m
    p = lambda x: math.comb(n, x) * math.comb(m, k - x) / math.comb(N, k)
    p0 = p(a)
    return min(1.0, sum(p(x) for x in range(max(0, k - m), min(k, n) + 1) if p(x) <= p0 * (1 + 1e-9)))


slower = lambda r: r['classes'].get('time.wall') == 'worse'
changed = lambda r: r['classes'].get('time.wall') in ('worse', 'better')
for a in [x for x in ('wz-new', 'wz-030-r3', 'wz-030-r5') if rows(x, 'AA')]:  # Linux: no v0.3.0 arms
    print(f"{a:10} wall only: false {sum(map(changed, rows(a, 'AA')))}/120 | +20% {sum(map(slower, rows(a, 'AB20')))}/60 "
          f"{ {p: sum(map(slower, rows(a, 'AB20', p))) for p in ('c17', 'c85', 'py')} } | +10% {sum(map(slower, rows(a, 'AB10')))}/30")

k = sum(map(slower, rows('wz-new', 'AB20')))
for b in OTHERS:
    y = rows(b, 'AB20')
    f = sum(r['verdict'] in ('worse', 'mixed') for r in y)
    print(f'+20%, wz-new by wall time {k}/60, {b} {f}/{len(y)}: p {fisher(k, 60, f, len(y)):.2g}')

for p in ('c17', 'c85', 'py'):
    q = rows('ref', 'AB20', p)
    print(f"{p}: wall {1000 * st.median(r['wall'][0] for r in R if r['arm'] == 'ref' and r['prog'] == p):.0f} ms | +20% work: wall x{st.median(r['wall'][1] / r['wall'][0] for r in q):.3f}, "
          f"peak memory x{st.median(r['peak'][1] / r['peak'][0] for r in q):.3f} (reference launcher)")
