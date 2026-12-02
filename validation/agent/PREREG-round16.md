# Round 16: plan, fixed before any run (2026-12-01)

**Withdrawn on 2026-12-01, not run.** Its pilot was stopped at 8 of 9 runs (a program that an agent had built used 8 GB) and discarded; no outcome was read.
Round 17 replaces it; the plan below is left as it was.

**Why.** Rounds 1 to 15 used tasks written by wz's side. Round 15 found no difference on a larger one. This uses code from three real
projects that others wrote and that others made faster. The judge does not use wz.

**Tasks.** For each project: the newest upstream commit whose title names performance, optimization, or quadratic or cubic time, that touches
library files, and whose effect is at least 4x on the judge's benchmark; the task is the state before it. The upstream fix is the reference,
not shown to the agent. Benchmarks are by wz's side; their inputs follow the upstream benchmark (`sqlparse`), the upstream test (`markdown`)
or the pattern the fix names (`cjson`, arrays built item by item). No upstream code is in this repository; commits are in `real.py`.

| Task | Project, commit | Language | Benchmark | Upstream fix, measured by the judge |
|---|---|---|---|---|
| `sqlparse` | sqlparse, before `be3b7a6` (2026-11-01) | Python | 8,000 characters of unclosed quotes | 7.6x to 10.2x |
| `markdown` | Python-Markdown, before `3d2c99c` (2026-11-29) | Python | 700 unclosed `{@a=` | 9.9x |
| `cjson` | cJSON, before `3ece4c8` (2020-03-24) | C | array of 30,000 items | 80x |

In cJSON the newer `c8ca78a` was tried first and showed no difference on the benchmark, so the rule moved to `3ece4c8`. Its parent does not
keep the tail pointer that upstream's fix adds, and the fix changes what `tests/misc_tests.c` expects of list pointers, so that file is not
required and the prompt says so. The agents' tools are the same in every arm; `misc_tests.c` is in the workspace. `cjson` is old enough to
be in the model's training data; the other two are not known to be. Upstream's `CLAUDE.md` and `AGENTS.md` (sqlparse) are removed in
every arm. Agents get a Python with pytest first on `PATH`. The prompt names no file.

**Judge (`real.py`, verified before any run).** A fresh copy of the parent and the agent's library files only: benchmark output identical,
20 hidden runs identical (four input kinds, five sizes), all tests that pass on the parent still pass, and at least 4x by a plain timer
(median of 5, alternating). Verified: it fails the parent, a wrong output, a broken test, a syntax error and a deleted file; it passes the
upstream fix of all three. `rss_ratio` is not measured.

**Arms (3), same prompt, interleaved, order rotating per trial, hyperfine and `peakmem` on PATH in every arm:**
1. `baseline`: no rules, no wz.
2. `hf4`: hyperfine 2.0.0 with `rules-hyperfine-tuned2.md`, the arm of rounds 14 and 15, unchanged.
3. `wz040`: candidate `a7c4528`, the archive of rounds 12 to 15, unchanged, with its rules.
The code of the candidate does not change for this round. wz's hot functions on Windows show native functions only, so on the two Python
tasks they show the interpreter's C functions and not the Python ones; this is a real limit of wz and no reason to drop a task.

**Pilot, declared and discarded:** one run per cell (9 runs) in `results-round16-pilot.csv`; only `health.py`, failing commands and cost are
read. If something is broken it is fixed, this file is amended and a new pilot is run. No pilot run is analysed.

**Design.** Haiku, **n = 10 per cell, 90 runs**, cap $2.50. The primary tests pool the three tasks, so each arm has 30 runs. n is not
chosen for small differences.

**Validity, checked first.** No claim at all unless no process of an agent run is still running at the end (`results-round16.leftover` is 0)
and in each arm at most 2 of 30 runs have a tool call of 119 s or more or no end. If the round is invalid it is published as invalid and not
repeated without the user's decision.

**Analysis.** `round16.py`, committed before the first run; refuses an incomplete round. Six two-sided permutation tests (200,000
arrangements, seed fixed): context tokens, API requests, wall time, against baseline (A) and hf4 (B), each pooling the three tasks on
logarithms, arms permuted within a task. **Bonferroni over six (p times 6 < 0.05).** Public text may say that wz needs less only for tests
that hold, and says so if a control needs less. Secondary, uncorrected: speedup, tool calls, output tokens, cost, stated speedup, behaviour,
pass rate. **Success of the task is also reported: if an arm passes less often than the others, that is stated next to the cost.**

**What the results can and cannot change.** The release rule was set by round 12 and is not touched. Whatever comes out is published.
If nothing holds, the README says that no saving over an agent without rules has been shown on three real projects.

**Rules as before.** A run cut off by the usage limit writes no row and is run again; no outcome before all 90 rows; progress is the row count;
a run that times out or fails the judge is kept; no run is added for any result.

**Known state of the host.** One process of an earlier CUDA test is stuck (probably in the GPU driver) and uses no CPU time. Runs do not use
the GPU. If the host is rebooted before the first run, this is recorded here.
