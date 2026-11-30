# wz against measurement tools: plan, fixed before the run (2026-11-29)

No AI takes part. One machine: Windows 11, Ryzen 7 5800X, 16 logical CPUs, desktop in use. Tools as installed by their documented way,
in a scratch folder: hyperfine 2.0.0, pyperf 2.11.0, asv 0.6.6, wz 0.3.0 (released) and wz `feat/stepwise-verdict` (asv's rule, MinGW
build). py-spy is for hot functions only. Not included and why: perf, samply, benchstat, Google Benchmark (Linux only, administrator
rights, Go only, C++ library only; they cannot measure an arbitrary command on Windows).

**Question.** Is wz at least as good as these tools at measuring, judging a change and staying short? "Not worse" is all that is sought.

**Programs** (work given in a file, so the command never changes): C++ 17 ms and 85 ms, Python about 160 ms.
**Arms** (each measures the pair A, then B; random order within a pair; pairs shuffled, fixed seed):
wz-new `run --repeat auto`; wz-030-r3 / wz-030-r5 (released v0.3.0); hf-def (`hyperfine` default, its own welch_ttest.py at p < 0.05);
hf-10 (`-r 10`, same script); pyperf-def (`pyperf command`, `compare_to`; only 15 AA and 8 AB20 per program, 55 s per pair); pyperf-10
(`-p 10 -n 1 -w 0 -l 1`); asv-def (defaults, `asv compare`; the command runs through a Python subprocess wrapper, part of asv's way);
naive-1 and naive-3 (one or three plain timings, "changed" if means differ by more than 5%, what people do without a tool); ref (a
separate launcher, 10 runs, no verdict: the clock the others are compared with).
**Pairs per program:** AA 40 (same work), AB10 10, AB20 20 (B has 10% or 20% more work). 70 x 3 programs = 210 pairs. Wall time of B is
then 7-18% longer, because start-up does not grow; the exact ratio is reported from ref.

**Outcomes.** (1) False verdict: "changed" (either direction; for wz improvement, regression or trade-off) on AA. (2) Found: "B is slower"
on AB20 (wz: regression or trade-off). Primary: wz-new against hf-def, pyperf-def, asv-def on (1) and (2): six Fisher exact tests, Holm,
0.05. Secondary, uncorrected: all other arms, AB10, per program, seconds per pair, agreement of reported wall with ref (median ratio,
spread between pairs), repetitions. Errors are kept as rows and counted apart (neither false nor found).
**Reading:** "better"/"worse" only if Holm p < 0.05, otherwise "no difference shown", with Wilson intervals. A wide interval is a limit, not
evidence of equality.

**Also, after the run, descriptive only:** characters and commands of each tool's text output (one full workflow per program, not the JSON
used by the harness), hot functions of known 75/25 programs (native and Python: wz, py-spy), what each tool reports (table).
**Stopping:** after all pairs; no pair is added, dropped or repeated. If the machine or a tool fails, the rows so far are reported.
**Known limits, accepted before:** written by wz's side, programs chosen by wz's side, one machine in use, three programs, Windows only, wz-new is a MinGW build not a release (v0.3.0 is).
