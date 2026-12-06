#!/usr/bin/env python3
"""How often does wz report a change that is not there, and find one that is?

  false_verdicts.py WZ WORKLOAD [COMPARISONS] [--quick]

WORKLOAD is a program that takes one number and works in proportion to it (validation/workload.cpp). Every comparison is
`wz run --repeat auto` against the previous run of the same command: nothing changed, so any verdict but "no significant
change" is false. Then the same with 10% and 20% more work. Each part runs as the machine is and with other programs
starting and stopping. Prints a table; exit 1 when false verdicts exceed 5% per deciding metric (10% with --quick)."""
import collections
import json
import multiprocessing
import os
import random
import subprocess
import sys
import tempfile
import time


def burner(stop, seed):
    rng = random.Random(seed)
    while not stop.is_set():
        end = time.time() + rng.uniform(0.2, 3)
        x = 1.0
        while time.time() < end and not stop.is_set():
            for _ in range(20000):
                x = x * 1.0000001 + 1e-9
        time.sleep(rng.uniform(0.2, 3))


def measure(wz, db, args, *opts):
    t = time.time()
    out = subprocess.run([wz, "run", "--json", "--db", db, "--repeat", "auto", *opts, "--", *args], capture_output=True, text=True,
                         encoding="utf-8")
    j = json.loads(out.stdout)
    return j, time.time() - t


def main():
    quick = "--quick" in sys.argv
    argv = [a for a in sys.argv[1:] if not a.startswith("--")]
    wz, work = argv[0], argv[1]
    total = int(argv[2]) if len(argv) > 2 else 500
    sizes = {"17 ms": "6", "85 ms": "30", "0.35 s": "150"}
    bad = False
    print("| program | machine | unchanged: false verdict | by metric | runs | seconds | +10% found | +20% found |")
    print("|---|---|---|---|---|---|---|---|", flush=True)
    for load in (False, True):
        stop = multiprocessing.Event()
        procs = [multiprocessing.Process(target=burner, args=(stop, i), daemon=True) for i in range(os.cpu_count())] if load else []
        for p in procs:
            p.start()
        for name, n in sizes.items():
            share = {"17 ms": 0.4, "85 ms": 0.4, "0.35 s": 0.2}[name]
            count = max(4, round(total * share / 2))
            with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
                db = os.path.join(d, "w.db")
                measure(wz, db, [work, n])
                false, metric, runs, secs = 0, collections.Counter(), 0, 0.0
                for _ in range(count):
                    j, s = measure(wz, db, [work, n])
                    runs += j["repeat"]
                    secs += s
                    v = j["diff"]["verdict"]
                    false += v != "no significant change"
                    for h in j["diff"]["headline"]:
                        metric[h["metric"]] += h["class"] in ("better", "worse")
                found = {}
                for pct in (10, 20):
                    hits, tries = 0, max(4, count // 5)
                    more = str(round(int(n) * (1 + pct / 100), 3))
                    for _ in range(tries):
                        measure(wz, db, [work, n], "--label", "base")
                        j, _s = measure(wz, db, [work, more], "--compare", "base")
                        hits += any(h["metric"] == "time.wall" and h["class"] == "worse" for h in j["diff"]["headline"])
                    found[pct] = f"{hits}/{tries}"
            worst = max(metric.values(), default=0)
            bad = bad or worst / count > (0.10 if quick else 0.05)
            print(f"| {name} | {'loaded' if load else 'as it is'} | {false}/{count} ({false / count:.1%}) | "
                  f"{', '.join(f'{k} {v}' for k, v in metric.items() if v) or '-'} | {runs / count:.1f} | {secs / count:.1f} | "
                  f"{found[10]} | {found[20]} |", flush=True)
        stop.set()
        for p in procs:
            p.terminate()
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
