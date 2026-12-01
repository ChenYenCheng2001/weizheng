# Round 10: plan, fixed before any run (2026-11-30, approved by the user, nothing has run)

**Question.** Does an agent with wz v0.4.0 (asv's rule, `--repeat auto`, the new `agent/wz.md`; also `--tee`, `--ignore-output`,
`--rules`, errors for unknown sort names, "largest share") still need less than an agent without wz, and is it at least as good as
with v0.3.0?

**How the agent gets the rules.** From 0.4.0 on the installer does not write them; the user asks the agent to save what
`wz --rules` prints. A run does not contain that step (once per computer): the text is placed word for word in the project's
CLAUDE.md, for both wz arms. Before the round, one Haiku call is asked to run `wz --rules` and save the output in the project's
CLAUDE.md; whether the file then equals the text is reported. It is not one of the 60 runs.

**Analysis.** `round10.py`, sha256 `b844696f…`, committed before the first run (`a98df82`) and tried on made-up rows only. It
refuses an incomplete round.

**Design.** Haiku, `matmul` and `hotspot`, three arms, **n = 10 per cell: 60 runs**. `baseline` (no wz); `wz030` (v0.3.0
release archive with the `agent/wz.md` of v0.3.0); `wz040` (the candidate with its own `agent/wz.md`). Arms interleaved, order
rotates per trial. Same prompt for every arm: the task alone. Data of rounds 1-9 are not pooled.

**Build.** `wz040` is the rehearsed MSVC release archive of the commit to be tagged, not a local build. The judge measures every
arm with it.

**Before the first run** (the only changes to `run_release.sh`, done, sha256 `4fd15960…`): one release archive (program and
`wz.md`) per arm; cells already in the CSV are skipped, so that a round can be resumed. The setup call above also shows whether
any other instruction file reaches the agent.

**Checks done before the first run** (2026-11-30, $0.005, not part of the 60): asked with the sentence of the README, Haiku saved
the rules word for word (4 turns). In an empty workspace no instruction file reached the agent. Archives: `wz040` from rehearsal
run 46411021835 of `91455eb` (sha256 `3e2b96db…`); `wz030` the published v0.3.0 (sha256 `1846fecc…`).

**Usage limit.** A run cut off by the limit writes no row and is run again after the reset, at its place in the order. The round
pauses and resumes; no outcome is looked at before all 60 rows exist. Progress is the row count only. A run that times out or
fails the judge is kept. Cost cap $0.50 (expected $0.30). If the cap or a second week of pauses is reached, it is reported as it is,
with the n reached. No run is added for any result.

**Primary** (wz040 against baseline, per task, two-sided permutation test on the mean, all arrangements): context tokens, API
requests, wall time. Six tests, Holm, family-wise 0.05.

**Secondary, uncorrected, not claimed:**

- wz040 against wz030: the same three outcomes with the difference and a 95% bootstrap interval. n = 10 cannot show equality; a
  wide interval is a limit. "Not worse" is said only if the interval excludes 15% worse.
- Speedup reached and pass rate, all arms. Round 9 had matmul 11.0x with wz and 15.7x without. If wz040 is below baseline with
  p < 0.05, the public text says so next to the time saved.
- Tool calls, wz calls, cost, output tokens, first-request prefix (what the longer `agent/wz.md` costs), report quality
  (`report_quality.py`, as in round 9; it favours the wz arms in `speedup correct`).

**After it.** The README tables get the numbers of wz040 against baseline, whatever they are, and round 9 moves to history.
v0.4.0 is released only if at least the context and request tests hold in both tasks (Holm < 0.05) and wz040 is not shown worse
than wz030 on any primary outcome (secondary interval does not lie wholly above +15%).

**Known limits, accepted in advance.** Two small tasks, one model, one host, desktop in use. The judge measures with wz in all
arms, and the stated-speedup check uses wz's clock (program start to exit). The release decision rule was written by wz's side.
