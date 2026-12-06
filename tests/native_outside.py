"""Windows: processes outside the job of a run are counted, as Windows starts Microsoft Store programs there.

native_outside.py WZ_BREAKAWAY WORKLOAD"""
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from native_fidelity import MIB, Run, check, failures, in_range


def main():
    wz, work = (str(Path(p).resolve()) for p in sys.argv[1:3])
    with tempfile.TemporaryDirectory(prefix="wz_outside_") as tmp:
        db = str(Path(tmp) / "runs.db")

        def run(*args, options=()):
            return Run(wz, db, [work, "outside", *map(str, args)], options)

        r = run("cpu", 2, 800)
        if r.code == 3:
            print("skip: this host does not let a process leave the job")
            return
        in_range("cpu: two busy threads", r, "time.cpu", 0.9, 1.75)
        in_range("cpu: sampled cores", r, "cpu.cores.sampled_max", 1.1, 2.6)
        in_range("processes", r, "os.processes.observed", 2, 4)
        check("process tree", r.related >= 1, f"{r.related} child_of relations")

        r = run("cpu", 1, 70)
        in_range("shorter than a sample interval", r, "time.cpu", 0.04, 0.14)

        r = run("mem", 256, 400)
        in_range("mem: exact peak", r, "memory.rss.peak", 256 * MIB, 320 * MIB)
        in_range("mem: sampled peak", r, "memory.rss.sampled_max", 230 * MIB, 330 * MIB)
        in_range("mem: 4 KiB faults", r, "memory.page_faults", 65536, 95000)

        r = run("io", 512, Path(tmp) / "data.bin")
        in_range("io: bytes written", r, "io.write.chars", 512 * MIB, 512 * MIB + 131072)

        r = run("spawn", 4, 400)
        in_range("descendants of it", r, "time.cpu", 0.9, 2.4)
        in_range("descendants: processes", r, "os.processes.observed", 6, 14)

        r = run("hot", 4000)
        in_range("hot: samples", r, "instruction.profile.samples", 200, 420)
        in_range("hot: hot_a", r, "instruction.profile.self_ratio", 0.67, 0.83, "function", "hot_a")

        r = run("hot", 600, options=("--repeat", "2"))
        in_range("hot: the repetition for hot functions", r, "instruction.profile.self_ratio", 0.5, 0.9, "function", "hot_a")

        out = subprocess.run([wz, "run", "--db", db, "--", work, "outside", "cpu", "1", "300"], text=True, capture_output=True, timeout=60).stdout
        check("said in the report", "outside the job" in out, out)

        # A run that is stopped takes them along.
        mark = str(Path(tmp).name) + "_stop"
        t = time.monotonic()
        subprocess.run([wz, "run", "--db", db, "--timeout", "1", "--", work, "outside", "idle", "20000", mark], capture_output=True, timeout=60)
        check("timeout: wz returns", time.monotonic() - t < 10, f"{time.monotonic() - t:.1f} s")
        left = subprocess.run(["powershell", "-NoProfile", "-Command", "@(Get-CimInstance Win32_Process | Where-Object { $_.CommandLine -like '*" + mark
                               + "*' -and $_.Name -eq 'native_workload.exe' }).Count"], text=True, capture_output=True, timeout=60).stdout.strip()
        check("timeout: nothing is left", left == "0", left)
    if failures:
        raise SystemExit(f"{len(failures)} failed: {failures}")


if __name__ == "__main__":
    main()
