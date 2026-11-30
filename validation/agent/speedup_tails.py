"""Post hoc: matmul runs with a speedup of 13 or more, without wz against with wz, rounds 9-12 (tail of the distribution)."""
import csv
import sys
from math import comb

sys.stdout.reconfigure(encoding='utf-8')
WZ = {'wzrun', 'wz030', 'wz040'}


def fisher(a, n, b, m):
    k, total = a + b, n + m
    p = lambda i: comb(n, i) * comb(m, k - i) / comb(total, k)
    seen = p(a)
    return sum(p(i) for i in range(max(0, k - m), min(n, k) + 1) if p(i) <= seen * (1 + 1e-9))


for limit in (11, 13, 15):
    a = n = b = m = 0
    for r in (9, 10, 11, 12):
        for row in csv.DictReader(open(f'results-round{r}.csv')):
            if row['task'] != 'matmul' or row['speedup'] in ('', 'nan') or row['arm'] not in WZ | {'baseline'}:
                continue
            x = float(row['speedup']) >= limit
            if row['arm'] == 'baseline':
                a, n = a + x, n + 1
            else:
                b, m = b + x, m + 1
    print(f'speedup >= {limit}: without wz {a}/{n} ({a / n:.0%})  with wz {b}/{m} ({b / m:.0%})  Fisher p {fisher(a, n, b, m):.3f}')
