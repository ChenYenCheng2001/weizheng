# Round 12: plan, fixed before any run (2026-11-30)

**Question.** Does wz help an agent because of what it is, or because of the rules it comes with? Rounds 1-11 compared wz and its
rules with nothing. An agent that had the rules and an existing tool was never tested (CLAUDE.md §9: "existing tools").

**Arms, same prompt (the task alone), same machine, hyperfine on PATH in every arm:**
1. `baseline`: no wz, no rules.
2. `hf`: hyperfine 2.0.0 (sha256 `3dec51ac…`) with the rules of `rules-hyperfine.md`: the structure and reporting text of wz's rules,
   adapted to what hyperfine does and does not do (it does not measure memory, compare output or show hot functions, and says so).
   989 bytes against wz's 1,092.
3. `wz040`: the candidate, its release archive and its rules.

**Design.** Haiku, `matmul` and `hotspot`, **n = 20 per cell, 120 runs**, interleaved, order rotating per trial. n comes from
resampling round 11: 10 per cell finds the hotspot time difference in 49% of draws, 20 in 79% (post hoc, rough). Data of rounds
1-11 are not pooled. The judge measures every arm with the candidate.

**Analysis.** `round12.py`, committed before the first run (its hash is below), refuses an incomplete round. Two-sided permutation
test on the means, 200,000 random arrangements, seed fixed. Two families of six (context tokens, API requests, wall time, two
tasks), each Holm at 0.05:
- **A** wz040 against baseline: the release rule.
- **B** wz040 against hf: what the public text may say. **If B does not hold for an outcome, the text does not claim an advantage
  over hyperfine with rules for it, and says it was tested.** If hf beats wz040, the text says so.

**Release rule** (as round 11, plus hidden inputs): (1) all six tests of A hold, (2) the stated speedup is within 30% of the judge in
at least 80% of the candidate's runs in each task, (3) passes the judge no less often than the baseline, (4) is right on hidden inputs
(`hidden.py`: 9 sizes for hotspot, 10 for matmul) no less often than the baseline, per task.

**Behaviour, secondary, not claimed:** how often agents checked other inputs or compared outputs (`behaviour.py`, rules fixed on
rounds 10 and 11, where 9 of 10 baseline hotspot runs checked other inputs against 3 of 10 and 0 of 10 with wz; all 120 finished
programs were right on every hidden input). Time spent on that is part of the wall time and is not removed from it: it is what the
arm does.

**Other secondary, uncorrected:** hf against baseline; speedup reached, memory, pass rate, tool calls, cost, output tokens, report
quality.

**Rules as before.** A run cut off by the usage limit writes no row and is run again; the round pauses and resumes; no outcome before
all 120 rows; progress is the row count; a run that times out or fails the judge is kept; cost cap $0.90 (expected $0.55); no run is
added for any result. If the rule is not met, it is published as it is.

**Known limits, accepted in advance.** Two small tasks, one model, one host in use. The rules of `hf` and the hidden inputs were
written by wz's side. hyperfine in the hf arm is a Windows build run without a shell (`-N`). Both tasks are easy enough that all arms
were right on hidden inputs so far, so round 12 can show a difference in effort but not one in correctness.

**Analysis hash.** `round12.py` sha256 `dec684fa…` (committed `d53269a`); `hidden.py`, `behaviour.py`, `rules-hyperfine.md` in the same commit.

**Build before the first run.** Candidate `a7c4528`, rehearsal run 46447591204 (CI 7/7, both platforms), Windows archive sha256 as
logged; `wz --rules` equals its file. hyperfine on PATH in every arm. Started after this line.
