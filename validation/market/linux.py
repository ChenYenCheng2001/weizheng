"""The comparison of market.py on Linux (PLAN-linux.md): the same programs, pairs, seed and tools, without the v0.3.0 arms.
market.py is used as it ran on Windows; only paths, the reference launcher and asv's command change.

  MARKET_SCRATCH=DIR MARKET_WZ=WZ python3 linux.py pilot|run      (DIR as made by setup_linux.sh)
Writes raw-linux.jsonl next to this file, and refuses to overwrite it."""
import hashlib, json, os, random, re, shutil, sys, time

import market as m

S = os.environ['MARKET_SCRATCH']
m.M = S + '/mkt'
m.WORK = m.M + '/work'
m.NEW = os.environ['MARKET_WZ']
m.HF = m.M + '/bin/hyperfine'
m.VPY = m.M + '/venv/bin/python'
m.REF = m.M + '/bin/ref_linux'
m.WF = m.M + '/bin/workload_f'
m.PY = '/usr/bin/python3'
m.PROGS = {'c17': ([m.WF], 6.0), 'c85': ([m.WF], 30.0), 'py': ([m.PY, m.HERE + '/job_f.py'], 1.0)}
m.ARMS = ['wz-new', 'hf-def', 'hf-10', 'pyperf-def', 'pyperf-10', 'asv-def', 'naive-1', 'naive-3', 'ref']


def arm_asv(prog, ua, ub):  # market.arm_asv with the venv's bin/ in place of Scripts/
    repo, asv = m.M + '/asvrepo', m.M + '/venv/bin/asv'
    shutil.rmtree(repo + '/results', ignore_errors=True)
    commits = m.sh(['git', 'log', '--format=%H'], cwd=repo).stdout.split()[:2][::-1]  # A, then B
    for h, u in zip(commits, (ua, ub)):
        at = m.put('cur.txt', u)
        env = dict(m.ENV, BENCH_CMD='|'.join(m.command(prog, at)))
        r = m.sh([asv, 'run', '--python=same', f'--set-commit-hash={h}'], cwd=repo, env=env)
        if r.returncode:
            raise RuntimeError('asv: ' + r.stderr[-300:] + r.stdout[-300:])
    r = m.sh([asv, 'compare', '--no-only-changed', commits[0], commits[1]], cwd=repo)
    line = [x for x in r.stdout.splitlines() if 'cmd.time_cmd' in x]
    if not line:
        raise RuntimeError('asv compare: ' + r.stdout[-300:] + r.stderr[-200:])
    mark = line[0].split('|')[1].strip()
    unit = {'ns': 1e-9, 'us': 1e-6, 'μs': 1e-6, 'ms': 1e-3, 's': 1.0}
    wall = []
    for c in line[0].split('|')[2:4]:
        x = re.match(r'\s*([\d.]+)(?:±[\d.]+)?\s*(ns|us|μs|ms|s)', c)
        wall.append(float(x.group(1)) * unit[x.group(2)] if x else None)
    return {'verdict': {'+': 'worse', '-': 'better', 'x': 'error', '!': 'error'}.get(mark, 'same'), 'mark': mark, 'wall': wall,
            'reps': None}


m.FUN['asv-def'] = arm_asv
for arm in ('wz-030-r3', 'wz-030-r5'):
    m.FUN.pop(arm, None)


def main():
    mode = sys.argv[1]
    os.makedirs(m.WORK, exist_ok=True)
    if mode == 'pilot':
        for p in m.PROGS:
            for arm in m.ARMS:
                r = m.pair(p, 'AA', arm)
                print(f"{p} {arm:11} {r['seconds']:6.1f} s wall {r.get('wall')} reps {r.get('reps')} "
                      f"{'ERROR ' + r['error'] if 'error' in r else 'ok'}", flush=True)
    elif mode == 'run':
        raw = os.path.join(m.HERE, 'raw-linux.jsonl')
        if os.path.exists(raw):
            sys.exit('raw-linux.jsonl exists; nothing is overwritten')
        digest = lambda f: hashlib.sha256(open(f, 'rb').read()).hexdigest()
        wz_version = m.sh([m.NEW, '--version']).stdout.strip()
        with open(raw, 'a', encoding='utf-8') as f:
            f.write(json.dumps({'plan_sha256': {x: digest(os.path.join(m.HERE, x)) for x in ('market.py', 'linux.py', 'PLAN-linux.md')},
                                'start': time.time(), 'N': m.N, 'seed': m.SEED, 'wz': wz_version}) + '\n')
            for i, (p, k, order) in enumerate(m.schedule(random.Random(m.SEED))):
                for arm in order:
                    r = m.pair(p, k, arm)
                    r['i'] = i
                    r['n_arms'] = len(order)
                    f.write(json.dumps(r) + '\n')
                f.flush()
        print('done')


if __name__ == '__main__':
    main()
