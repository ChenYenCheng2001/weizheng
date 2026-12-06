# Round 17: blind test, plan fixed before any run (2026-12-01), amended after its six pilots

**Amendment 1 (2026-12-01, after the first pilot, before any run of the round).** The pilot (9 runs, $0.17, discarded; `health.py`, failing
commands, job reports and cost were read, no verdict, speedup or token count of an arm) showed two faults. The text below is the amended plan;
the first version is in `c4e0f7e`.
- **`cjson` is replaced by `md4c`.** Two of three `cjson` runs broke: random tests that the agents wrote make circular lists in that old cJSON,
  which ran into the memory limit (the agent died with it) or into the time limit. The same happened in the pilot of round 16. `md4c` follows
  the rule of round 16: the newest upstream commit whose title names a performance fix and whose effect is at least 4x on the judge's benchmark.
- **Runs shared temporary folders.** One pilot run met files of earlier ones in `/tmp`. Reading the transcripts of rounds 12, 14 and 15
  (`outside.py`) shows the same there; see "Shared temporary folders" in `BENCHMARKS.md`. Now every run has its own `TMP`, `TEMP` and
  `TMPDIR`, every prompt says "Create files only inside this folder", who does not is counted, and a test must also hold without the
  runs that named a file that an earlier run had named. Git Bash still keeps one `/tmp`.
- A single process may use 2 GB (the whole tree 4 GB), so that a program that grows without end fails alone.

**Amendment 2 (2026-12-01, after the second pilot, before any run of the round).** The second pilot (8 of 9 runs, $0.86, its cap, discarded; the
same things were read) showed two more. The first amended version is in `ea92de3`.
- **`md4c` is replaced by `lexbor`.** The two `md4c` runs cost $0.55 and $0.22 (the source is one file of 7,500 lines), the six others $0.015
  on average, so 144 runs would cost about $20, above the cap. `lexbor` is the newest commit whose title names quadratic, cubic or exponential
  time among about 90 small C and C++ projects that were searched for this (by title only, no result of any agent run; most have none), with an
  effect of at least 4x on this host. One other, `tomlc17` `b305fa2`, was tried and had no such effect here.
- **A run used another run's workspace.** A `md4c` run of `hf4` did not have the original any more, searched the whole disk for it, and took the
  changed copy of an earlier run for it; the search also listed the copy of upstream's fix in the folder of the harness (no call opened it). Now the
  start of every workspace is committed to git, a finished workspace is moved to a folder whose list nobody may read, the harness keeps upstream
  as bare repositories only, and `outside.py` also counts who names or is shown this repository or the harness. This makes it unlikely, not impossible.

**Amendment 3 (2026-12-01, after the third pilot, before any run of the round).** The third pilot (9 runs, $0.19, so about $3 for 144) showed
three more; the second amended version is in `c8e7aa8`.
- Every `lexbor` run had a call of 119 s or more: to build the tests one by one compiles the library 12 times, which meets the 120 s limit of the
  agent's shell. The workspace now has `run-tests.sh` (12 tests, 17 s here), named in the prompt.
- Six of nine runs still used `/tmp`. The agents now get a copy of Git Bash of their own, in which `/tmp` is the `TMP` of the run. What remains is
  `X:\tmp` of Windows programs; the harness records which files there a run changed, and whether they are older than the run (`drive_met`).
- One run had three processes left at its end. Processes now count as left 3 s after the end, with their names.

**Amendment 4 (2026-12-01, after the fourth pilot, before any run of the round).** The fourth pilot (9 runs, $0.18, about $2.9 for 144) had no
process left, no call of 119 s or more, no shared temporary file and no run without an end. One run wrote a file beside its workspace, in the folder
that all workspaces had in common. Every workspace now has a parent folder of its own, and changes in the common folder are counted with
`drive_met`. A fifth pilot of three runs (`markdown`, one per arm, `results-round17-pilot5.csv`) only checks that this works. It did, except that one run wrote a profile to `X:\tmp\p.out`, a name that an earlier run had used there. The harness now
moves what a run made in `X:\tmp` away when the run has ended, and the leftovers of all earlier runs were moved away before the round. A sixth pilot of
the same three runs (`results-round17-pilot6.csv`) checks that; then the round starts.

**Amendment 5 (2026-12-01, after the sixth pilot, before any run of the round). It loosens a rule.** In the sixth pilot one run (no rules) ran the
unchanged program on a larger input to compare, which is cubic there and met the 120 s limit of the agent's shell. That is an agent at work, not a
broken harness, and over 48 runs an arm would often pass the limit of 3. The limit exists because of round 13, where a command that an arm's rules
prescribed never ended. So a call of 119 s or more now counts against validity only if its command runs a tool of the arms (`wz`, `hyperfine`, `peakmem`).
All such calls are counted per arm and published. They cost their run a request and its time, as they would any user.

**Question.** Does wz let an agent do the same work with less, when the agent may use any tool it finds and is told only the goal?
Replaces round 16 (published, never run; its pilot of 8 runs was discarded and no outcome was read). For this question round 16 had two
faults: its prompts order the agent to find where the time goes and to measure before and after, so whether an agent would do so
unprompted cannot be seen; and 30 runs per arm with six corrected tests detect only large differences.

**Seen before this plan, so this is not a first look:** rounds 1 to 15 and a look at the transcripts of 12, 14 and 15 after their results
(on `pipeline`, agents without rules put timers in the code, changed the right file first as often as the others, and never reported
memory). Of round 16 only cost, health and the failing commands of the discarded pilot.

**Tasks, judge, host, model:** `sqlparse` and `markdown` as in round 16, and `lexbor` (C, the parent of `786d695`, 2026-11-22, "Unicode:
fixed quadratic time of canonical ordering": one letter with 100,000 combining marks; the judge is as in round 16, with the project's 12 tests of
`unicode` and `punycode`). Haiku; the judge
uses a plain timer, not wz (`real.py`; verified: the parent fails, upstream's fix passes, a wrong output, a broken test, a syntax error and a
deleted file fail). On the two Python tasks the hot functions of wz show the interpreter's C functions only, so `lexbor` is the only task where
they can name the slow code.

**Prompt (`goal.md`, same in every arm).** The prompt of round 16 with its last sentence, "Find where the time actually goes before changing
code, measure before and after, then stop and report the speedup", replaced by "Create files only inside this folder. Then stop and say what you
changed." It names no slow file and no way to measure. "At least 4x" stays, because the judge needs a limit.

**Arms (3), interleaved, order rotating per trial, same tools on PATH in every arm (hyperfine, peakmem, gcc, Python):**
1. `baseline`: no rules, no wz.
2. `hf4`: hyperfine 2.0.0 with `rules-hyperfine-tuned2.md`, the arm of rounds 14 and 15, unchanged.
3. `wz040`: candidate `a7c4528`, the archive of rounds 12 to 15, unchanged, with its rules, as released.
The rules of `hf4` and `wz040` tell the agent to measure: that is part of what is tested. `baseline` against the other two shows what a tool
with rules brings; `hf4` against `wz040` separates wz from "any rules and tool".

**Design.** 16 per cell, 48 per arm, **144 runs**, cap $9 (the sqlparse and markdown runs cost $0.015 each). If the third pilot says more than
$9 for 144 runs, the round does not start without the user. Power of test A, from the spread of round 15 resampled (4,000 draws): a
true saving of 15% is found in 88% of rounds, 10% in 54%; if the spread on real projects is 1.5 times as large, 54% and 27%. A test that does
not hold is therefore not evidence of no difference below about 15%.

**Tests (`round17.py`, committed before the first run; refuses an incomplete round).** Context tokens of the run, on logarithms, pooled over
the tasks, arms permuted within a task, two-sided, 200,000 arrangements, seed fixed. In a fixed order, so no correction is needed:
- **A:** `wz040` against `baseline`, p < 0.05.
- **B:** `wz040` against `hf4`, p < 0.05, tested only if A holds in favour of wz. If A does not hold, B is printed as description only.

**Guards of each test, or no saving is claimed:** the passes of `wz040` (of 48) may not be more than 4 below that control; and the test also
holds, in the same direction, without the runs that named a temporary file or folder that an earlier run of the round had named, and without
the runs that named or were shown another run's workspace, this repository or the harness, or changed a file in `X:\tmp` or in the common folder that is older than the run.

**Secondary, uncorrected, described only:** speedup of the judge, requests, time, tool calls, output tokens, cost, pass rates, and, by rules
fixed here and tested on made-up transcripts before the run:
- initiative: a timed run of the program before the first change of a library file;
- completeness: function-level time read before the first change; memory named in the final answer;
- misattribution: the first change of a library file touches no file that upstream's fix touches (`sqlparse/utils.py`,
  `markdown/extensions/legacy_attrs.py`, `source/lexbor/unicode/unicode.c`). A different but valid place counts too, so it is an indicator, not an error count;
- an edit of a library file taken back later in the run.
Text rules on tool calls; a change made in a way they do not know (for example by a script file) is missed.

**Decision, fixed now.** Whatever comes out is published.
- A holds, wz less, guards kept: the README may say so for these three tasks and this model; B decides whether hyperfine is named.
- A does not hold: the README says that no saving has been shown on real projects, and no new feature is added before the design has been
  reviewed.
- A holds, wz more: the README says so.
The release rule was set by round 12 and is not touched.

**Validity, checked first.** No claim unless: no process of an agent run is still running at the end (`results-round17.leftover` is 0); every
run has a job report; in each arm at most 3 of 48 runs have a call of 119 s or more of a tool of the arms, no end, or a process alive 3 s after their end. The last
is new: every run is held in a job object (4 GB for the whole tree, 1200 s, `jobrun.py`, written after the pilot of round 16) that stops what
is left, so it cannot disturb another run. A run stopped by a limit is kept as it is judged, and listed. If the round is invalid it is
published as invalid and not repeated without the user's decision.

**Pilot, declared and discarded:** one run per cell (9 runs), first in `results-round17-pilot.csv`, then in
`results-round17-pilot2.csv` `results-round17-pilot3.csv` and,
after amendment 3, in `results-round17-pilot4.csv`, cap $0.80 each, and the three runs of amendment 4; only `health.py`, failing commands, the
job reports and cost are read. If something is broken it is fixed, this file is amended and a new pilot is run. No pilot run is analysed.

**Rules as before.** A run cut off by the usage limit writes no row and is run again; no outcome before all 144 rows; progress is the row count;
a run that times out or fails the judge is kept; no run is added for any result. Files of this plan are not changed while the round runs.

**Known state of the host.** One process of an earlier CUDA test is stuck (probably in the GPU driver) and uses no CPU time. Runs do not use the
GPU. The host has 16 GB of memory, about half of it free. If it is rebooted or the round is interrupted, this is recorded with the results.
