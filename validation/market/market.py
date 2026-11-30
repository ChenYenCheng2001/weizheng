"""wz against the measurement tools people use, on one machine, without any AI. PLAN fixed before the run (see PLAN.md).

  market.py run          the experiment (one pair of sessions per arm, interleaved); appends to raw.jsonl, refuses to overwrite
  market.py pilot        one pair per program and arm, prints seconds and errors only (no verdicts)
  market.py sizes        text workflow of every tool once, characters an agent would read
Arms measure the same two sessions: A, then B. Same program text (c17, c85, py) with the work given in a file, so the command
never changes; hyperfine gets two commands in one call, its documented use.
"""
import json, os, random, re, shutil, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
S = os.environ.get('MARKET_SCRATCH', '')
M = S + '/mkt'
NEW = S + '/bw/bin/wz.exe'
V030 = os.environ.get('MARKET_WZ030', '')
HF = M + '/hyperfine/hyperfine-v2.0.0-x86_64-pc-windows-msvc/hyperfine.exe'
VPY = M + '/venv/Scripts/python.exe'
REF = M + '/bin/ref.exe'
WF = M + '/bin/workload_f.exe'
WORK = M + '/work'
PY = sys.executable.replace('\\', '/')
PROGS = {'c17': ([WF], 6.0), 'c85': ([WF], 30.0), 'py': ([PY, HERE.replace('\\', '/') + '/job_f.py'], 1.0)}
SEED = 20261201
N = {'AA': 40, 'AB10': 10, 'AB20': 20}  # pairs per program; fixed before the run
LIMIT = {'pyperf-def': {'AA': 15, 'AB10': 0, 'AB20': 8}}  # 55 s per pair: only the first pairs of each kind and program
ARMS = ['wz-new', 'wz-030-r3', 'wz-030-r5', 'hf-def', 'hf-10', 'pyperf-def', 'pyperf-10', 'asv-def', 'naive-1', 'naive-3', 'ref']
ENV = dict(os.environ, PYTHONUTF8='1', PYTHONIOENCODING='utf-8')


def sh(cmd, timeout=600, **kw):
    r = subprocess.run(cmd, capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=timeout, env=kw.pop('env', ENV), **kw)
    return r


def put(name, value):
    with open(os.path.join(WORK, name), 'w') as f:
        f.write(repr(float(value)))
    return '@' + WORK + '/' + name


def command(prog, at):
    return PROGS[prog][0] + [at]


def med(x):
    x = sorted(x)
    n = len(x)
    return x[n // 2] if n % 2 else (x[n // 2 - 1] + x[n // 2]) / 2


def arm_wz(exe, rep, prog, ua, ub):
    db = os.path.join(WORK, f'wz-{random.getrandbits(40):x}.db')
    out, res = [], {}
    for u in (ua, ub):
        at = put('cur.txt', u)
        r = sh([exe, 'run', '--json', '--db', db, '--repeat', rep, '--', *command(prog, at)])
        out.append(json.loads(r.stdout))
    d = out[1]['diff']
    v = d['verdict']
    res['verdict'] = {'regression': 'worse', 'improvement': 'better', 'trade-off': 'mixed', 'too few repetitions': 'few', 'no significant change': 'same'}.get(v, v)
    res['classes'] = {h['metric']: h['class'] for h in d['headline'] if h['metric'] in ('time.wall', 'time.cpu', 'memory.rss.peak')}
    res['raw_verdict'] = v
    res['wall'] = [d['a']['wall_s'], d['b']['wall_s']]
    res['reps'] = out[1].get('repeat')
    for f in (db, db + '-wal', db + '-shm'):
        if os.path.exists(f):
            os.remove(f)
    return res


def arm_hf(extra, prog, ua, ub):
    a, b = put('a.txt', ua), put('b.txt', ub)
    js = os.path.join(WORK, 'hf.json')
    if os.path.exists(js):
        os.remove(js)
    cmds = [' '.join(f'"{w}"' for w in command(prog, x)) for x in (a, b)]
    r = sh([HF, *extra, '--export-json', js, *cmds])
    if r.returncode:
        raise RuntimeError('hyperfine: ' + r.stderr[-300:])
    res = json.load(open(js))['results']
    T = [[m['time_wall_clock']['value'] for m in x['measurements']] for x in res]
    w = sh([VPY, '-I', '-c', f"import sys; sys.path.insert(0, r'{M}/hfscripts'); sys.argv=['w', r'{js}']; import runpy; runpy.run_path(r'{M}/hfscripts/welch_ttest.py', run_name='__main__')"])
    if w.returncode:
        raise RuntimeError('welch: ' + w.stderr[-300:])
    sig = 'A statistically significant' in w.stdout
    hi = sum(T[1]) / len(T[1]) > sum(T[0]) / len(T[0])
    return {'verdict': ('worse' if hi else 'better') if sig else 'same', 'wall': [med(x) for x in T], 'reps': len(T[0]),
            'printed_ratio': sum(T[1]) / len(T[1]) / (sum(T[0]) / len(T[0]))}


def arm_pyperf(extra, prog, ua, ub):
    files, walls = [], []
    for i, u in enumerate((ua, ub)):
        at = put('cur.txt', u)
        f = os.path.join(WORK, f'pp{i}.json')
        if os.path.exists(f):
            os.remove(f)
        c = command(prog, at)
        r = sh([VPY, '-I', '-m', 'pyperf', 'command', *extra, '-o', f, '--name', 'w', '--', *c])
        if r.returncode:
            raise RuntimeError('pyperf: ' + r.stderr[-300:])
        files.append(f)
        vals = [v for run in json.load(open(f))['benchmarks'][0]['runs'] for v in run.get('values', [])]
        walls.append(med(vals))
    r = sh([VPY, '-I', '-m', 'pyperf', 'compare_to', *files])
    o = r.stdout
    v = 'same' if 'Not significant' in o else 'worse' if 'slower' in o else 'better' if 'faster' in o else 'error:' + o[-200:]
    return {'verdict': v, 'wall': walls, 'reps': None, 'out': o[-300:]}


def arm_asv(prog, ua, ub):
    repo = M + '/asvrepo'
    shutil.rmtree(repo + '/results', ignore_errors=True)
    commits = sh(['git', 'log', '--format=%H'], cwd=repo).stdout.split()
    commits = commits[:2][::-1]  # first commit, then second: A, B
    for h, u in zip(commits, (ua, ub)):
        at = put('cur.txt', u)
        env = dict(ENV, BENCH_CMD='|'.join(command(prog, at)))
        r = sh([M + '/venv/Scripts/asv.exe', 'run', '--python=same', f'--set-commit-hash={h}'], cwd=repo, env=env)
        if r.returncode:
            raise RuntimeError('asv: ' + r.stderr[-300:] + r.stdout[-300:])
    r = sh([M + '/venv/Scripts/asv.exe', 'compare', '--no-only-changed', commits[0], commits[1]], cwd=repo)
    line = [l for l in r.stdout.splitlines() if 'cmd.time_cmd' in l]
    if not line:
        raise RuntimeError('asv compare: ' + r.stdout[-300:] + r.stderr[-200:])
    mark = line[0].split('|')[1].strip()
    cell = line[0].split('|')[2:4]
    unit = {'ns': 1e-9, 'us': 1e-6, 'μs': 1e-6, 'ms': 1e-3, 's': 1.0}
    wall = []
    for c in cell:
        m = re.match(r'\s*([\d.]+)(?:±[\d.]+)?\s*(ns|us|μs|ms|s)', c)
        wall.append(float(m.group(1)) * unit[m.group(2)] if m else None)
    return {'verdict': {'+': 'worse', '-': 'better', 'x': 'error', '!': 'error'}.get(mark, 'same'), 'mark': mark, 'wall': wall, 'reps': None}


def refrun(prog, u):
    at = put('cur.txt', u)
    return json.loads(sh([REF, *command(prog, at)]).stdout)


def arm_naive(k, prog, ua, ub):
    a = [refrun(prog, ua)['wall'] for _ in range(k)]
    b = [refrun(prog, ub)['wall'] for _ in range(k)]
    x, y = sum(a) / k, sum(b) / k
    return {'verdict': 'same' if abs(y - x) <= .05 * x else 'worse' if y > x else 'better', 'wall': [x, y], 'reps': k}


def arm_ref(prog, ua, ub):
    a = [refrun(prog, ua) for _ in range(10)]
    b = [refrun(prog, ub) for _ in range(10)]
    return {'verdict': None, 'wall': [med([r['wall'] for r in a]), med([r['wall'] for r in b])], 'cpu': [med([r['cpu'] for r in a]), med([r['cpu'] for r in b])],
            'peak': [med([r['peak'] for r in a]), med([r['peak'] for r in b])], 'reps': 10}


FUN = {
    'wz-new': lambda p, a, b: arm_wz(NEW, 'auto', p, a, b), 'wz-030-r3': lambda p, a, b: arm_wz(V030, '3', p, a, b),
    'wz-030-r5': lambda p, a, b: arm_wz(V030, '5', p, a, b),
    'hf-def': lambda p, a, b: arm_hf([], p, a, b), 'hf-10': lambda p, a, b: arm_hf(['-r', '10'], p, a, b),
    'pyperf-def': lambda p, a, b: arm_pyperf([], p, a, b),
    'pyperf-10': lambda p, a, b: arm_pyperf(['-p', '10', '-n', '1', '-w', '0', '-l', '1'], p, a, b),
    'asv-def': arm_asv, 'naive-1': lambda p, a, b: arm_naive(1, p, a, b), 'naive-3': lambda p, a, b: arm_naive(3, p, a, b), 'ref': arm_ref,
}
FACTOR = {'AA': 1.0, 'AB10': 1.1, 'AB20': 1.2}


def pair(prog, kind, arm):
    base = PROGS[prog][1]
    t = time.time()
    row = {'prog': prog, 'kind': kind, 'arm': arm}
    try:
        row.update(FUN[arm](prog, base, base * FACTOR[kind]))
    except Exception as e:  # kept as an error row, never dropped
        row['error'] = repr(e)[:400]
    row['seconds'] = round(time.time() - t, 3)
    row['t'] = round(t, 1)
    return row


def schedule(rng):
    jobs = [(p, k) for p in PROGS for k, n in N.items() for _ in range(n)]
    rng.shuffle(jobs)
    out, count = [], {}
    for p, k in jobs:
        order = rng.sample(ARMS, len(ARMS))
        for arm, lim in LIMIT.items():
            c = count.get((arm, p, k), 0)
            count[arm, p, k] = c + 1
            if c >= lim[k]:
                order.remove(arm)
        out.append((p, k, order))
    return out


def main():
    mode = sys.argv[1]
    os.makedirs(WORK, exist_ok=True)
    if mode == 'pilot':
        for p in PROGS:
            for arm in ARMS:
                r = pair(p, 'AA', arm)
                print(f"{p} {arm:11} {r['seconds']:6.1f} s reps {r.get('reps')} {'ERROR ' + r['error'] if 'error' in r else 'ok'}", flush=True)
    elif mode == 'run':
        raw = os.path.join(HERE, 'raw.jsonl')
        if os.path.exists(raw):
            sys.exit('raw.jsonl exists; nothing is overwritten')
        rng = random.Random(SEED)
        with open(raw, 'a', encoding='utf-8') as f:
            f.write(json.dumps({'plan_sha256': __import__('hashlib').sha256(open(__file__, 'rb').read()).hexdigest(), 'start': time.time(), 'N': N, 'seed': SEED}) + '\n')
            for i, (p, k, order) in enumerate(schedule(rng)):
                for arm in order:
                    r = pair(p, k, arm)
                    r['i'] = i
                    r['n_arms'] = len(order)
                    f.write(json.dumps(r) + '\n')
                f.flush()
        print('done')


if __name__ == '__main__':
    main()
