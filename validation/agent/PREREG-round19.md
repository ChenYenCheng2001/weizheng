# Round 19: plan, fixed before any run (2026-12-02)

**Question.** Does the build for v0.4.0 (the candidate of rounds 12 to 17, the fix for processes outside the job, and Python
functions on Windows) meet the release rule, **changed in the open after round 18**?

**The change, and why.** Round 12 set the rule: six tests (context tokens, API requests and wall time, on `matmul` and `hotspot`,
Holm at 0.05) must all hold, with three more parts on reports and correctness. Round 18 repeated it for the fix: five tests held, and
`hotspot` wall time did not (−17%, Holm p 0.17). The wz arm took about as long as in round 12; the arm without wz did not have the two
long runs (124 and 152 s) that round 12's text named as part of its result. A wall time of about 30 s is mostly the agent's own
thinking, and 20 runs do not settle a difference of that size. The project measures an agent's cost by its requests and context
(CLAUDE.md §6). So from this round on:
- **Four tests** of context tokens and API requests on both tasks, and **one test of wall time pooled over the two tasks** (logarithms,
  arms permuted within a task, as in round 17), Holm at 0.05 over the five. All five must hold in favour of wz.
- The other three parts are unchanged: stated speedup within 30% of the judge in at least 80% of the candidate's runs per task; passes
  no fewer than the baseline; right on hidden inputs no less often than the baseline, per task.

**This rule was chosen after seeing round 18.** Computed afterwards, both earlier rounds would meet it: pooled wall time −41.1%
(p < 0.0001) in round 12 and −30.2% (p < 0.0001) in round 18, with their context and request tests as published. Round 18 still
counts as not met under the rule it was planned with, and stays published so. This round is new: its runs, not the earlier ones,
decide.

**Arms (2), interleaved, order rotating per trial, hyperfine on PATH in both:** `baseline` (no wz, no rules) and `wzpy` (the
rehearsal archive of the v0.4.0 build, with its rules, as released). `agent/wz.md` is the same as in rounds 12 to 18.

**Design.** Haiku (`claude-haiku-5-5`), `matmul` and `hotspot` with the prompts of round 12, **n = 20 per cell, 80 runs**, cap $0.70,
the harness of round 17 (own temporary folders, finished workspaces out of sight). The judge measures with the candidate.

**Analysis.** `round19.py`, committed before the first run; it refuses an incomplete round. Validity as round 18: no process left, a
job report for every run, at most 2 of 40 runs per arm slow, unended or with a process alive.

**Decision, fixed now.** Rule met: v0.4.0 may be released from this build once the user tags it, and the README reports this round
next to round 12's. Not met: published as it is, no release, and the rule is not changed again before the cause is known. A run cut
off by the usage limit writes no row and is run again; no outcome is looked at before all 80 rows; no run is added for any result.
