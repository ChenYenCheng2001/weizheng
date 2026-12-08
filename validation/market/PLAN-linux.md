# wz against measurement tools on Linux: plan, fixed before the run (2026-12-08)

The Windows comparison ([PLAN.md](PLAN.md), 2026-11-29) repeated on Linux, because its results held for one machine and Windows only.
No AI takes part. Same machine (Ryzen 7 5800X, 16 logical CPUs), Ubuntu 24.04 under WSL2, CLOCK_MONOTONIC checked against
CLOCK_MONOTONIC_RAW before the run. Tools at the versions of the Windows run, installed by `setup_linux.sh`: hyperfine 2.0.0 with its
`scripts/welch_ttest.py`, pyperf 2.11.0, asv 0.6.6. wz: the development build named in the first line of `raw-linux.jsonl` (v0.4.0
with the changes since; the verdict rule is the released one, asv's).

**Unchanged from PLAN.md:** programs (`workload_f` at 6 and 30 units, `job_f.py` at 1 unit, here with the system Python 3.12),
pairs per program (AA 40, AB10 10, AB20 20; pyperf-def only 15 AA and 8 AB20), seed, random order, the arms' settings, the verdict
words, both outcomes, the primary tests (wz-new against hf-def, pyperf-def, asv-def on false verdicts in AA and on "B is slower" in
AB20: six Fisher exact tests, Holm, 0.05), the reading rule, errors kept as rows and counted apart, and stopping after all pairs.

**Changed:** no v0.3.0 arms (wz-030-r3, wz-030-r5): they served a release decision that is made. The reference launcher is
`ref_linux.cpp` (fork to wait4, CLOCK_MONOTONIC, rusage). `linux.py` sets paths and runs `market.py`'s functions as they ran.

**Known limits, accepted before:** written by wz's side, programs chosen by wz's side, one machine, WSL2 is not a native Linux
install, three programs. The wz build is not a release.

Analysis: `python3 analyze.py raw-linux.jsonl`, then `posthoc.py` likewise for wall time only (decided after the Windows run, so
here it is planned).
