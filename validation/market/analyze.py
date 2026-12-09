"""Analysis of raw.jsonl exactly as PLAN.md says. Every row is used; errors are counted apart."""
import collections, json, math, os, statistics as st, sys

sys.stdout.reconfigure(encoding='utf-8')
HERE = os.path.dirname(os.path.abspath(__file__))
L = [json.loads(x) for x in open(sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, 'raw.jsonl'), encoding='utf-8')]
head, R = L[0], L[1:]
ARMS = ['wz-new', 'wz-030-r3', 'wz-030-r5', 'hf-def', 'hf-10', 'pyperf-def', 'pyperf-10', 'asv-def', 'naive-1', 'naive-3']
ARMS = [a for a in ARMS if any(r['arm'] == a for r in R)]  # raw-linux.jsonl has no v0.3.0 arms
PROGS = ['c17', 'c85', 'py']


def fisher(a, n, b, m):
    k, N = a + b, n + m
    p = lambda x: math.comb(n, x) * math.comb(m, k - x) / math.comb(N, k)
    p0 = p(a)
    return min(1.0, sum(p(x) for x in range(max(0, k - m), min(k, n) + 1) if p(x) <= p0 * (1 + 1e-9)))


def wilson(k, n, z=1.96):
    if not n:
        return (0, 1)
    p, d = k / n, 1 + z * z / n
    c, w = (p + z * z / (2 * n)) / d, z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / d
    return c - w, c + w


# wz 'mixed' (trade-off) counts as a change (A/A) and as slower (A/B)
false = lambda r: r.get('verdict') in ('worse', 'better', 'mixed')
found = lambda r: r.get('verdict') in ('worse', 'mixed')
rows = lambda a, k, p=None: [r for r in R if r['arm'] == a and r['kind'] == k and (p is None or r['prog'] == p) and 'error' not in r]
f = lambda k, n: f'{k}/{n} ({k / n:.1%}; {wilson(k, n)[0]:.0%}-{wilson(k, n)[1]:.0%})' if n else '-'

ps = head['plan_sha256']  # Windows: market.py; Linux: market.py, linux.py, PLAN-linux.md
print('plan sha256:', ps[:16] if isinstance(ps, str) else {k: v[:16] for k, v in ps.items()}, '| sessions', len(R), '| pairs', len({r['i'] for r in R}),
      '| hours', round((R[-1]['t'] - head['start']) / 3600, 2))
print('errors:', collections.Counter((r['arm'], r['error'][:60]) for r in R if 'error' in r) or 'none')
print('verdict words:', {a: dict(collections.Counter(r.get('verdict') for r in R if r['arm'] == a)) for a in ARMS})

print('\n== outcomes, all programs')
for a in ARMS:
    A, T, W = rows(a, 'AA'), rows(a, 'AB20'), rows(a, 'AB10')
    few = sum(r['verdict'] == 'few' for r in A + T)
    sec = [r['seconds'] for r in A]
    print(f"{a:11} false {f(sum(map(false, A)), len(A)):26} | found +20% {f(sum(map(found, T)), len(T)):26} | +10% {f(sum(map(found, W)), len(W)):24} | "
          f"s/pair median {st.median(sec):5.1f} | few {few}")

print('\n== per program: false | found +20%')
for a in ARMS:
    print(f'{a:11} ' + ' | '.join(f"{p}: {sum(map(false, rows(a, 'AA', p)))}/{len(rows(a, 'AA', p))}, {sum(map(found, rows(a, 'AB20', p)))}/{len(rows(a, 'AB20', p))}" for p in PROGS))

print('\n== primary: wz-new against, Fisher two-sided, Holm over 6')
P = []
for b in ('hf-def', 'pyperf-def', 'asv-def'):
    for kind, g in (('AA', false), ('AB20', found)):
        x, y = rows('wz-new', kind), rows(b, kind)
        P.append((fisher(sum(map(g, x)), len(x), sum(map(g, y)), len(y)), b, 'false' if kind == 'AA' else 'found +20%',
                  f'wz-new {sum(map(g, x))}/{len(x)}, {b} {sum(map(g, y))}/{len(y)}'))
P.sort()
h = 0
for i, (p, b, what, txt) in enumerate(P):
    h = max(h, min(1, p * (6 - i)))
    print(f'{b:11} {what:11} {txt:40} p {p:.2g}  Holm {h:.2g}')

print('\n== real ratio B/A from ref (median of pairs)')
for k in ('AA', 'AB10', 'AB20'):
    print(k, {p: round(st.median(r['wall'][1] / r['wall'][0] for r in rows('ref', k, p)), 3) for p in PROGS})

print('\n== reported wall of A against ref in the same pair: median ratio, and spread of A between pairs (sd/median of log), all A/A and A/B')
ref = {(r['i']): r for r in R if r['arm'] == 'ref'}
for a in ARMS:
    q = {p: [] for p in PROGS}
    for r in R:
        if r['arm'] == a and 'error' not in r and r['wall'][0] and r['i'] in ref:
            q[r['prog']].append((r['wall'][0] / ref[r['i']]['wall'][0], math.log(r['wall'][0])))
    print(f'{a:11} ' + ' | '.join(f"{p}: {st.median(x for x, _ in q[p]):.2f}x, sd {st.pstdev(y for _, y in q[p]):.1%}" for p in PROGS))
p = {x: [math.log(r['wall'][0]) for r in R if r['arm'] == 'ref' and r['prog'] == x] for x in PROGS}
print('ref sd of log wall', {x: f'{st.pstdev(v):.1%}' for x, v in p.items()})

print('\n== seconds per pair (median), all kinds')
for a in ARMS:
    print(f"{a:11} " + ' | '.join(f"{p} {st.median(r['seconds'] for r in R if r['arm'] == a and r['prog'] == p and 'error' not in r):.1f}" for p in PROGS))
