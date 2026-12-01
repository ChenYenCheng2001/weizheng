# Round 17: blind test, plan fixed before any run (2026-12-01)

**Question.** Does wz let an agent do the same work with less, when the agent may use any tool it finds and is told only the goal?
Replaces round 16 (published, never run; its pilot of 8 runs was discarded and no outcome was read). For this question round 16 had two
faults: its prompts order the agent to find where the time goes and to measure before and after, so whether an agent would do so
unprompted cannot be seen; and 30 runs per arm with six corrected tests detect only large differences.

**Seen before this plan, so this is not a first look:** rounds 1 to 15 and a look at the transcripts of 12, 14 and 15 after their results
(on `pipeline`, agents without rules put timers in the code, changed the right file first as often as the others, and never reported
memory). Of round 16 only cost, health and the failing commands of the discarded pilot.

**Tasks, judge, host, model:** as round 16 (`real.py`; sqlparse, markdown, cjson; Haiku; the judge uses a plain timer, not wz). All three are
kept. On the two Python tasks the hot functions of wz show the interpreter's C functions only, so `cjson` is the only task where they can
name the slow code.

**Prompt (`goal.md`, same in every arm).** The prompt of round 16 with its last sentence, "Find where the time actually goes before changing
code, measure before and after, then stop and report the speedup", replaced by "Then stop and say what you changed." It names no file and no
way to measure. "At least 4x" stays, because the judge needs a limit.

**Arms (3), interleaved, order rotating per trial, same tools on PATH in every arm (hyperfine, peakmem, gcc, Python):**
1. `baseline`: no rules, no wz.
2. `hf4`: hyperfine 2.0.0 with `rules-hyperfine-tuned2.md`, the arm of rounds 14 and 15, unchanged.
3. `wz040`: candidate `a7c4528`, the archive of rounds 12 to 15, unchanged, with its rules, as released.
The rules of `hf4` and `wz040` tell the agent to measure: that is part of what is tested. `baseline` against the other two shows what a tool
with rules brings; `hf4` against `wz040` separates wz from "any rules and tool".

**Design.** 16 per cell, 48 per arm, **144 runs**, cap $9 (the 8 pilot runs of round 16 cost $0.050 each, so about $7.2). If the new pilot says
more than $9 for 144 runs, the round does not start without the user. Power of test A, from the spread of round 15 resampled (4,000 draws): a
true saving of 15% is found in 88% of rounds, 10% in 54%; if the spread on real projects is 1.5 times as large, 54% and 27%. A test that does
not hold is therefore not evidence of no difference below about 15%.

**Tests (`round17.py`, committed before the first run; refuses an incomplete round).** Context tokens of the run, on logarithms, pooled over
the tasks, arms permuted within a task, two-sided, 200,000 arrangements, seed fixed. In a fixed order, so no correction is needed:
- **A:** `wz040` against `baseline`, p < 0.05.
- **B:** `wz040` against `hf4`, p < 0.05, tested only if A holds in favour of wz. If A does not hold, B is printed as description only.

**Guard of each test:** the passes of `wz040` (of 48) may not be more than 4 below that control; otherwise no saving is claimed.

**Secondary, uncorrected, described only:** speedup of the judge, requests, time, tool calls, output tokens, cost, pass rates, and, by rules
fixed here and tested on made-up transcripts before the run:
- initiative: a timed run of the program before the first change of a library file;
- completeness: function-level time read before the first change; memory named in the final answer;
- misattribution: the first change of a library file touches no file that upstream's fix touches (`sqlparse/utils.py`,
  `markdown/extensions/legacy_attrs.py`, `cJSON.c`). A different but valid place counts too, so it is an indicator, not an error count;
- an edit of a library file taken back later in the run.
Text rules on tool calls; a change made in a way they do not know (for example by a script file) is missed.

**Decision, fixed now.** Whatever comes out is published.
- A holds, wz less, guard kept: the README may say so for these three tasks and this model; B decides whether hyperfine is named.
- A does not hold: the README says that no saving has been shown on real projects, and no new feature is added before the design has been
  reviewed.
- A holds, wz more: the README says so.
The release rule was set by round 12 and is not touched.

**Validity, checked first.** No claim unless: no process of an agent run is still running at the end (`results-round17.leftover` is 0); every
run has a job report; in each arm at most 3 of 48 runs have a tool call of 119 s or more, no end, or a process alive at their end. The last
is new: every run is held in a job object (4 GB for the whole tree, 1200 s, `jobrun.py`, written after the pilot of round 16) that stops what
is left, so it cannot disturb another run. A run stopped by a limit is kept as it is judged, and listed. If the round is invalid it is
published as invalid and not repeated without the user's decision.

**Pilot, declared and discarded:** one run per cell (9 runs) in `results-round17-pilot.csv`, cap $0.80; only `health.py`, failing commands, the
job reports and cost are read. If something is broken it is fixed, this file is amended and a new pilot is run. No pilot run is analysed.

**Rules as before.** A run cut off by the usage limit writes no row and is run again; no outcome before all 144 rows; progress is the row count;
a run that times out or fails the judge is kept; no run is added for any result. Files of this plan are not changed while the round runs.

**Known state of the host.** One process of an earlier CUDA test is stuck (probably in the GPU driver) and uses no CPU time. Runs do not use the
GPU. The host has 16 GB of memory, about half of it free. If it is rebooted or the round is interrupted, this is recorded with the results.
