"""Descriptive part of PLAN.md: text an agent would read per tool, and hot functions with a known answer."""
import json, os, re, subprocess, sys
import market as m

sys.stdout.reconfigure(encoding='utf-8')
sh = lambda c, **kw: subprocess.run(c, capture_output=True, text=True, encoding='utf-8', errors='replace', env=kw.pop('env', m.ENV), timeout=900, **kw)
OUT = os.path.join(m.HERE, 'sizes.txt')
log = open(OUT, 'w', encoding='utf-8')


def say(*a):
    print(*a)
    print(*a, file=log, flush=True)


def wz_text(exe, rep, prog, ua, ub):
    db = m.WORK + '/x.db'
    t = []
    for u in (ua, ub):
        at = m.put('cur.txt', u)
        r = sh([exe, 'run', '--db', db, '--repeat', rep, '--', *m.command(prog, at)])
        t.append(r.stdout + r.stderr)
    for f in (db, db + '-wal', db + '-shm'):
        if os.path.exists(f):
            os.remove(f)
    return 2, t


def hf_text(extra, prog, ua, ub):
    a, b = m.put('a.txt', ua), m.put('b.txt', ub)
    js = m.WORK + '/hf.json'
    cmds = [' '.join(f'"{w}"' for w in m.command(prog, x)) for x in (a, b)]
    r = sh([m.HF, *extra, '--export-json', js, *cmds])
    w = sh([m.VPY, '-I', '-c', f"import sys; sys.path.insert(0, r'{m.M}/hfscripts'); sys.argv=['w', r'{js}']; import runpy; runpy.run_path(r'{m.M}/hfscripts/welch_ttest.py', run_name='__main__')"])
    return 2, [r.stdout + r.stderr, w.stdout]


def pyperf_text(extra, prog, ua, ub):
    t, fs = [], []
    for i, u in enumerate((ua, ub)):
        at = m.put('cur.txt', u)
        f = m.WORK + f'/pt{i}.json'
        if os.path.exists(f):
            os.remove(f)
        r = sh([m.VPY, '-I', '-m', 'pyperf', 'command', *extra, '-o', f, '--name', 'w', '--', *m.command(prog, at)])
        t.append(r.stdout + r.stderr)
        fs.append(f)
    r = sh([m.VPY, '-I', '-m', 'pyperf', 'compare_to', *fs])
    return 3, t + [r.stdout + r.stderr]


def asv_text(prog, ua, ub):
    import shutil
    repo = m.M + '/asvrepo'
    shutil.rmtree(repo + '/results', ignore_errors=True)
    commits = sh(['git', 'log', '--format=%H'], cwd=repo).stdout.split()[:2][::-1]
    t = []
    for h, u in zip(commits, (ua, ub)):
        at = m.put('cur.txt', u)
        r = sh([m.M + '/venv/Scripts/asv.exe', 'run', '--python=same', f'--set-commit-hash={h}'], cwd=repo, env=dict(m.ENV, BENCH_CMD='|'.join(m.command(prog, at))))
        t.append(r.stdout + r.stderr)
    r = sh([m.M + '/venv/Scripts/asv.exe', 'compare', *commits], cwd=repo)
    return 3, t + [r.stdout + r.stderr]


WHAT = {'wz-new': lambda p, a, b: wz_text(m.NEW, 'auto', p, a, b), 'wz-030-r5': lambda p, a, b: wz_text(m.V030, '5', p, a, b),
        'hf-def': lambda p, a, b: hf_text([], p, a, b), 'pyperf-10': lambda p, a, b: pyperf_text(['-p', '10', '-n', '1', '-w', '0', '-l', '1'], p, a, b),
        'asv-def': asv_text}
for p in m.PROGS:
    base = m.PROGS[p][1]
    for a, fn in WHAT.items():
        n, t = fn(p, base, base * 1.2)
        say(f'{p:4} {a:10} commands {n}  characters {sum(map(len, t))}')
        if p == 'c85':
            say('\n'.join(f'    | {l}' for x in t for l in x.splitlines())[:3500])

# hot functions with a known answer, 75/25
hot = m.S + '/bw/bin/native_workload.exe'
py = m.HERE + '/py_hot.py'
open(py, 'w').write('import time\n'
                    'def hot_a(n):\n    x = 1.0\n    for _ in range(n): x = x * 1.0000001 + 1e-9\n    return x\n'
                    'def hot_b(n):\n    x = 1.0\n    for _ in range(n): x = x * 1.0000001 + 1e-9\n    return x\n'
                    'end = time.perf_counter() + 4\nwhile time.perf_counter() < end:\n    hot_a(30000)\n    hot_b(10000)\n')
db = m.WORK + '/h.db'
for name, cmd in (('native 75/25 (4 s)', [hot, 'hot', '4000']), ('python 75/25 (4 s)', [m.PY, py])):
    r = sh([m.NEW, 'run', '--db', db, '--', *cmd])
    lines = [l for l in r.stdout.splitlines() if l.startswith('hot')]
    say(f'wz {name}: {lines}')
for f in (db, db + '-wal', db + '-shm'):
    if os.path.exists(f):
        os.remove(f)
raw = m.WORK + '/pyspy.txt'
r = sh([m.M + '/venv/Scripts/py-spy.exe', 'record', '-o', raw, '--format', 'raw', '-r', '100', '--', m.PY.replace('/', '\\'), py])
say('py-spy exit', r.returncode, (r.stdout + r.stderr)[-300:])
if os.path.exists(raw):
    c = {}
    for l in open(raw, encoding='utf-8', errors='replace'):
        s, n = l.rsplit(' ', 1)
        leaf = s.split(';')[-1]
        c[leaf] = c.get(leaf, 0) + int(n)
    tot = sum(c.values()) or 1
    say('py-spy python 75/25 (4 s), top:', [(k, f'{v / tot:.1%}') for k, v in sorted(c.items(), key=lambda x: -x[1])[:5]])
