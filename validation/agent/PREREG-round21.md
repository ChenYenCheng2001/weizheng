# Round 21: plan, fixed before any run (2026-12-09)

**Question.** With its rule changed to check several inputs in one call, does wz let an agent use less context on real Python projects,
when the agent is told only the goal?

**Why this round.** Round 20 (160 runs) showed no saving: −4.2% (95% interval −11.7% to +3.8%). Afterwards, from its transcripts (described
only; `context_split.py`, in this plan's commit): about 50% to 70% of a run's context is the prefix that every request sends again, so context follows the
number of requests. wz agents ran wz the minimum, once before and once after the change, but then ran the program by hand on more inputs to
compare its output (the program run by hand after the first change, by this round's rule on round 20: `markdown` 3/40 without wz, 6/40 with;
`sqlparse` 14/40 and 21/40), as wz's rule told them ("That is one input: where the result must stay correct, run others yourself"). The rule
now says (#25): "To check several inputs in the same call, put them in one command, which is compared as a whole:
`wz run --repeat auto -- sh -c 'PROGRAM INPUT1; PROGRAM INPUT2'`". Checked once on a toy program with Store Python before this plan
(output compared, hot function named, fewer samples under `sh -c`).

**Seen before this plan:** rounds 1 to 20 as published, the transcripts of rounds 12 to 20 after their results, and the analysis above.

**Tasks, prompt, judge, host, model:** exactly as round 20: `sqlparse` and `markdown` (`real.py`, `tasks/*/goal.md`, the goal and its
constraints, no word about measuring), the same Store Python 3.13.14 venv with pytest 9.2.0, the same harness and hyperfine/peakmem build,
Haiku (`claude-haiku-5-5`).

**Arms (2), interleaved, order rotating per trial, hyperfine and peakmem on PATH in both:**
1. `baseline`: no rules, no wz.
2. `wzrule`: the rehearsal archive of `main` at `4d19bad` (run 48292106349: v0.5.0 with #25), with its rules.

**Design.** **40 per cell, 80 per arm, 160 runs**, cap $4 (round 20: $2.49). Power, from round 20's spread: as round 20, a true saving of
15% is found in about 88% of rounds, 10% in about 44%.

**Test (`round21.py`, committed before the first run; refuses an incomplete round).** As round 20: context tokens of the run, on logarithms,
pooled over the two projects, arms permuted within a project, two-sided, 200,000 arrangements, seed fixed: **A: `wzrule` against
`baseline`, p < 0.05.** Guards as round 20: `wzrule` passes at most 6 of 80 fewer than the baseline; the test also holds, in the same
direction, without the runs that named another run's temporary file or workspace, this repository or the harness, or changed an older file in
`X:\tmp`.

**Secondary, uncorrected, described only:** as round 20, and the program run by hand after the first change (the rule above). Round 20 against
round 21 is described only: other days, not randomized.

**Validity, checked first:** as round 20.

**Decision, fixed now.** Whatever comes out is published.
- A holds, wz less, guards kept: the README may say that on these two Python projects, with this model, wz with this rule used less context
  than no rules, and that round 20 without it did not show it.
- A does not hold: the README says that the rule did not show a saving either. Rounds 22 and 23 (other questions) go ahead either way.
- A holds, wz more: the README says so.

**Rules as before.** A pilot of 4 runs (one per cell), discarded, only checks that the harness and the build work. A run cut off by the
usage limit writes no row and is run again; no outcome is looked at before all 160 rows; progress is the row count; no run is added for
any result. Files of this plan are not changed while the round runs; no other work runs on the host while it runs.
