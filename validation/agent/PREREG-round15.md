# Round 15: plan, fixed before any run (2026-12-01)

**Why.** Rounds 1-14 used two tiny single-file tasks. Round 14 found no difference against hyperfine with tuned rules that holds, and
round 12 holds against no rules. "Two small tasks" is the weakest point of all public numbers. This adds one larger task.

**Task.** `tasks/pipeline`: seven files, 220 lines: parse, join, aggregate, rank, print; synthetic orders, 1.3 s. At least 4x
faster with byte-identical output, build `g++ -O2 -o report *.cpp`. The task names no file and no function. The slow part is a linear
search in `join.cpp`; `aggregate.cpp`, `parse.cpp` and `report.cpp` hold slow-looking code that matters little. Verified before any run:
the judge fails the original, a wrong output, a fix too slow, a build error and a stray `.cpp` with a second `main`; it passes a reference
fix (7.4x for the search alone). Hidden inputs: 0, 1, 2, 7, 8, 9, 100, 1000, 5000, 20000.
The task is by wz's side. It asks for speed and output only, not for memory.

**Arms (3), same prompt, interleaved, order rotating per trial, hyperfine and `peakmem` on PATH in every arm:**
1. `baseline`: no rules, no wz.
2. `hf4`: hyperfine 2.0.0 with `rules-hyperfine-tuned2.md`, the arm of round 14, unchanged.
3. `wz040`: candidate `a7c4528`, the archive of rounds 12 to 14, unchanged, with its rules.
The code of the candidate does not change for this round.

**Pilot, declared and discarded:** one run per arm in `results-round15-pilot.csv`; only `health.py` and failing commands are read, to see
whether task and harness work. If they do not, they are fixed, this file is amended and a new pilot is run. No pilot run is analysed.

**Design.** Haiku, **n = 20 per cell, 60 runs**, cap $0.60. n is not chosen for small differences; in round 14 the 95% interval of a
difference was about 20 points wide.

**Validity, checked first.** No claim at all unless no process of an agent run is still running at the end (`results-round15.leftover`
is 0) and in each arm at most 2 of 20 runs have a tool call of 119 s or more or no end. If the round is invalid it is published as
invalid and not repeated without the user's decision.

**Analysis.** `round15.py`, committed before the first run; refuses an incomplete round. Two-sided permutation test on the means (200,000
arrangements, seed fixed): context tokens, API requests, wall time, against baseline (A) and against hf4 (B). **Bonferroni over all six
(p times 6 < 0.05), stricter than round 14.** The public text may say wz needs less only for tests that hold, and says so if a control
needs less. Secondary, uncorrected: speedup, tool calls, output tokens, cost, stated speedup, hidden inputs, behaviour.

**What the results can and cannot change.** The release rule was set by round 12 and is not touched. If wz does not beat hf4 here, the
README keeps saying that no advantage over a well set-up hyperfine has been shown. One more task by wz's side, one model, one host,
Windows: still not a real project.

**Rules as before.** A run cut off by the usage limit writes no row and is run again; no outcome before all 60 rows; progress is the row
count; a run that times out or fails the judge is kept; no run is added for any result.

**Amended before the first run (2026-12-01, after the pilot).** The pilot (3 runs, discarded) had no failing call, no hang, no leftover
process; only its health and cost were read. (1) `health.py` did not know the task name; fixed, old rounds give the same numbers. (2) The
pilot cost $0.009 per run, so the cap rises from $0.60 to $0.75, the cap of earlier rounds. Nothing else changes.
