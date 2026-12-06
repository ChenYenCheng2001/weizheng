# Round 14: plan, fixed before any run (2026-12-01)

**Why.** Round 13 compared wz with an agent that has hyperfine and rules tuned for it, and is invalid: the memory command in those rules
(written by wz's side, tried only on a program that exists, called "tested" in PREREG-round13.md) never ends when PowerShell does not
find the program. 19 tool calls of the hyperfine arm took 60 s or more, and two such loops were left using a core each until after the
round. Its outcomes are known and favour wz (four of six tests), so repeating it is not a search for significance: it can only remove
an advantage wz did not earn. Round 13 stays published as invalid with its numbers; nothing of rounds 1–13 is pooled.

**Question.** As round 13: does wz need less than an agent with hyperfine and the best rules wz's side can write?

**Arms (2):**
1. `hf4`: hyperfine 2.0.0 (exe sha256 `e42ed192…`) with `rules-hyperfine-tuned2.md`: the rules of round 13, with the PowerShell command
   replaced by `peakmem PROGRAM ARGS` (`peakmem.cpp`, built with g++; in the arm's bin). It was tried on: success, exit code, arguments
   with spaces and quotes, a path with a space, a Git Bash `/tmp` path with and without `.exe`, a missing program (Git Bash and
   backslash path), no arguments, being cut off by a timeout (nothing left running). All as expected.
2. `wz040`: candidate `a7c4528`, the archive of rounds 12 and 13, and its rules.
hyperfine and peakmem are on PATH in both arms. Same prompt, machine and isolation, interleaved, order rotating per trial.

**Pilot, declared and discarded:** 4 runs of `hf4` (2 per task, own file `results-round14-pilot.csv`). Only `health.py` and the text of
failing commands are read, to see whether the rules break. If they do, they are fixed, this file is amended, and a new pilot is run. No
run of the pilot enters the analysis.

**Design.** Haiku, `matmul` and `hotspot`, **n = 20 per cell, 80 runs**, cap $0.75. The judge measures both arms with the candidate.

**Validity, checked first.** The round makes no claim at all unless (a) no process started by an agent run is still running at the end
(`results-round14.leftover` is 0; run14.sh writes it) and (b) in each arm at most 2 of 40 runs contain a tool call of 119 s or more or
have no end. This applies to both arms.

**Analysis.** `round14.py`, committed before the first run, refuses an incomplete round. Two-sided permutation test on the means,
200,000 arrangements, seed fixed. Family of six (context tokens, API requests, wall time, two tasks), Holm at 0.05. **The public text may
say wz needs less than hyperfine with rules only for the tests that hold here.** If hf4 needs less, the text says so. Round 12's
comparison with no wz is not affected.

**Secondary, uncorrected:** as round 13, including the share of `matmul` runs reaching 11× and 13×.

**Rules as before.** A run cut off by the usage limit writes no row and is run again; no outcome before all 80 rows; progress is the row
count; a run that times out or fails the judge is kept; no run is added for any result. If this round is invalid too, it is published as
invalid, and no further repeat is made without the user's decision.

**Known limits, accepted in advance.** As round 13: two small tasks, one model, one host in use; the tasks ask for what wz prints; the
control is written by wz's side, and `peakmem` is not an existing tool but a help to the control.
