"""Windows: check what wz records against workloads with a known answer, and that the rest is an explicit unknown.

native_fidelity.py WZ WORKLOAD"""
from contextlib import closing
import json
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile

MIB = 1 << 20
failures = []


class Run:
    def __init__(self, wz, db, args, options=()):
        out = subprocess.run([wz, "collect", "--db", db, "--json", *options, "--", *args],
                             text=True, capture_output=True, timeout=60)
        self.code = out.returncode
        assert out.returncode in (0, 3), (args, out.stdout, out.stderr)
        self.id = json.loads(out.stdout)["run"]
        sql = ("SELECT m.metric_id, n.kind, n.name, m.value, m.status, m.reason FROM metrics m "
               f"JOIN nodes n ON n.id = m.node_id WHERE m.run_id = {self.id}")
        self.rows = {}
        with closing(sqlite3.connect(db)) as c:
            for metric, kind, name, value, status, reason in c.execute(sql):
                self.rows.setdefault((metric, kind), []).append((name, value, status, reason))
            self.related = c.execute(f"SELECT count(*) FROM relations WHERE run_id={self.id} AND kind='child_of'").fetchone()[0]

    def get(self, metric, kind="run", name=None):
        for n, value, status, reason in self.rows.get((metric, kind), []):
            if name is None or name in n:
                return value, status, reason
        return None, "absent", ""


def check(label, ok, detail):
    print(f"{'ok  ' if ok else 'FAIL'} {label}: {detail}")
    if not ok:
        failures.append(label)


def in_range(label, run, metric, low, high, kind="run", name=None):
    value, status, reason = run.get(metric, kind, name)
    check(label, status == "ok" and low <= value <= high, f"{metric}={value} {status} {reason} want [{low}, {high}]")


def explicit(label, run, metric, statuses=("unsupported", "unknown")):
    value, status, reason = run.get(metric)
    check(label, value is None and status in statuses and reason, f"{metric} {status}: {reason}")


def main():
    wz, work = (str(Path(p).resolve()) for p in sys.argv[1:3])
    with tempfile.TemporaryDirectory(prefix="wz fidelity ") as tmp:
        db = str(Path(tmp) / "runs.db")

        def run(*args, options=()):
            return Run(wz, db, [work, *map(str, args)], options)

        r = run("cpu", 2, 800)
        in_range("cpu: two busy threads", r, "time.cpu", 0.9, 1.75)
        in_range("cpu: mean cores", r, "cpu.cores.mean", 1.1, 2.1)
        in_range("cpu: sampled cores", r, "cpu.cores.sampled_max", 1.1, 2.6)

        r = run("cpu", 1, 20)
        in_range("cpu: 20 ms is not lost to accounting ticks", r, "time.cpu", 0.008, 0.06)

        r = run("idle", 300)
        in_range("idle: sleeping is not CPU time", r, "time.cpu", 0, 0.05)
        value, status, _ = r.get("instruction.profile.samples")
        check("idle: sleeping is not sampled", status != "ok" or value < 5, f"{value} {status}")

        r = run("mem", 256, 400)
        in_range("mem: exact peak", r, "memory.rss.peak", 256 * MIB, 320 * MIB)
        in_range("mem: sampled peak", r, "memory.rss.sampled_max", 230 * MIB, 320 * MIB)
        in_range("mem: 4 KiB faults", r, "memory.page_faults", 65536, 90000)

        r = run("io", 64, Path(tmp) / "data.bin")
        in_range("io: bytes written", r, "io.write.chars", 64 * MIB, 64 * MIB + 65536)
        in_range("io: 64 writes", r, "io.write.syscalls", 64, 80)
        explicit("io: storage layer", r, "io.write.bytes")

        r = run("spawn", 4, 400)
        in_range("spawn: CPU of descendants", r, "time.cpu", 0.9, 2.4)
        in_range("spawn: processes", r, "os.processes.observed", 5, 12)
        check("spawn: process tree", r.related >= 4, f"{r.related} child_of relations")

        r = run("threads", 8, 400)
        in_range("threads: sampled", r, "os.threads.sampled_max", 9, 14)

        r = run("hot", 4000)
        in_range("hot: one sample per 10 ms", r, "instruction.profile.samples", 200, 420)
        in_range("hot: hot_a", r, "instruction.profile.self_ratio", 0.67, 0.83, "function", "hot_a")
        in_range("hot: hot_b", r, "instruction.profile.self_ratio", 0.17, 0.33, "function", "hot_b")
        in_range("hot: symbolized", r, "instruction.profile.unresolved_ratio", 0, 0.1)
        explicit("hot: no PMU", r, "instruction.ipc")

        # CPU package energy: a whole-system meter, or an explicit unknown where the machine has none.
        r = run("cpu", 4, 1500)
        if r.get("energy.cpu.package")[1] == "ok":
            in_range("energy: 1.5 s of four busy threads", r, "energy.cpu.package", 5, 600)
        else:
            explicit("energy: no meter", r, "energy.cpu.package")
        dedicated = r.get("gpu.process.memory.dedicated.sampled_max")
        if dedicated[1] == "ok":
            in_range("gpu: a CPU program uses none", r, "gpu.process.memory.dedicated.sampled_max", 0, 0)
            in_range("gpu: a CPU program runs no engine", r, "gpu.process.engine.time", 0, 0)
        else:
            explicit("gpu: no WDDM counters", r, "gpu.process.memory.dedicated.sampled_max")

        r = run("gpu", 256, 1200)
        if r.code == 3 or dedicated[1] != "ok":
            print("skip gpu: no hardware GPU or no WDDM counters")
        else:
            in_range("gpu: 256 MiB of buffers", r, "gpu.process.memory.dedicated.sampled_max", 256 * MIB, 400 * MIB)
            in_range("gpu: copies run on an engine", r, "gpu.process.engine.time", 0.01, 10)

        r = run("cpu", 4, 500)
        in_range("cpu: every thread is profiled", r, "instruction.profile.samples", 80, 220)

        r = run("cpu", 1, 100, options=("--only", "cpu"))
        explicit("--only: profile off", r, "instruction.profile.samples", ("not_collected",))
        in_range("--only: cpu on", r, "time.cpu", 0.04, 0.2)

        with closing(sqlite3.connect(db)) as c:
            silent = c.execute("SELECT count(*) FROM metrics WHERE status != 'ok' AND ifnull(reason, '') = ''").fetchone()[0]
        check("no silent unknowns", silent == 0, f"{silent} rows without a reason")
    if failures:
        raise SystemExit(f"{len(failures)} failed: {failures}")


if __name__ == "__main__":
    main()
