# Round 11: plan, fixed before any run (2026-11-30, approved by the user: "照建議")

**Question.** Round 10 failed its release rule (slower than v0.3.0) and showed that wz changes the time it measures. Does an agent
with the changed candidate need less than an agent without wz, and are the speedups it states right?

**Changes since round 10.** Hot functions come from one more run that is not timed (several repetitions). `--repeat auto` stops
at 3 s with at least 4 repetitions, and goes on to 10 when fewer cannot decide against the run compared with (never over 30 s).
`agent/wz.md`: "up to 11 times" instead of 10. Nothing else that reaches the agent.

**Design.** As round 10: Haiku, `matmul` and `hotspot`, three arms, **n = 10 per cell, 60 runs**, interleaved, order rotating per
trial, prompt the task alone. `baseline` (no wz); `wz030` (v0.3.0 as released, the same archive, sha256 `1846fecc…`); `wz040` (the
candidate, rehearsed MSVC archive of the commit named below). The judge measures every arm with the candidate. Data of rounds
1-10 are not pooled.

**Analysis.** `round11.py`, sha256 `2d6221ee…`, committed before the first run; tried on the data of round 10, which it does not
pass (stated speedups). It refuses an incomplete round.

**Primary** (wz040 against baseline, per task, two-sided permutation test on the mean): context tokens, API requests, wall time.
Six tests, Holm, family-wise 0.05.

**Release rule, loosened after round 10 failed, before this round.** v0.4.0 may be released if (1) all six primary tests hold,
(2) at least 8 of 10 wz040 runs in **each** task state a speedup within 30% of the judge, (3) wz040 passes the judge no less often
than the baseline. What was dropped: "not shown worse than v0.3.0 on time" (v0.3.0 repeats 3 times, too few for asv's test). The
public text says that it was dropped and why. Time against v0.3.0 is reported with its interval, not decided on.

**Secondary, uncorrected, not claimed:** wz040 against wz030; speedup reached, pass rate, tool calls, wz calls, cost, output tokens,
report quality, the baseline's and v0.3.0's agreement with the judge.

**Rules as in round 10:** a run cut off by the usage limit writes no row and is run again; pauses and resumes; no outcome before
all 60 rows; progress is the row count only; a run that times out or fails the judge is kept; cost cap $0.50 (expected $0.30);
no run is added for any result.

**Known limits, accepted in advance.** As round 10. The stated-speedup score counts any number in the message within 30%. The fast
`matmul` is bimodal (0.3 s and 0.5 s), so some disagreement is noise; baseline agreed 10 of 10 in round 10.

**Build and checks before the first run.** Candidate `5982270`, rehearsal run 46432973870, Windows archive sha256 `05407563…`;
`wz --rules` equals its `agent/wz.md` (line endings aside). CI 7/7 and both platforms of the rehearsal succeeded.
