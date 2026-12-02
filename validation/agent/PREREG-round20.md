# Round 20: plan, fixed before any run (2026-12-02)

**Question.** With Python functions in its hot functions, does wz let an agent use less context on real Python projects, when the agent
is told only the goal?

**Why this round.** Round 17 (144 runs, goal-only prompt, three projects) showed no saving. On its two Python projects the wz agents still
ran cProfile before their first change in 16 of 16 runs per task, as the others did: wz named no Python function, and on this host it saw
only the launcher of Microsoft Store Python in a venv (fixed in #16). Recomputed from round 17's rows with this round's analysis, the
candidate of round 17 used +11.5% context against no rules on these two projects (95% interval −7.9% to +30.5%, p 0.27). The v0.4.0 build
names the Python function (`91% split_unquoted_newlines (sqlparse/utils.py:36)`, `90% LegacyAttrs.handleAttributes (legacy_attrs.py:58)`
on these projects, the places of the upstream fixes). This round tests whether that changes the cost.

**Seen before this plan:** rounds 1 to 19 as published, the transcripts of rounds 12, 14, 15 and 17 after their results, and what wz
prints on these two projects (above). Round 19 (the release test) may have run before this round; it uses other tasks.

**Tasks, prompt, judge, host, model:** `sqlparse` and `markdown` exactly as in round 17 (`real.py`, `tasks/*/goal.md`: the goal and its
constraints, no word about measuring), Store Python 3.13 in a venv, the harness of round 17 (own temporary folders and parent folder,
finished workspaces out of sight, job objects), Haiku (`claude-haiku-5-5`).

**Arms (2), interleaved, order rotating per trial, hyperfine and peakmem on PATH in both, as in round 17:**
1. `baseline`: no rules, no wz.
2. `wzpy`: the rehearsal archive of the v0.4.0 build (run 46915262795, `921d145`), with its rules, as released.

**Design.** **40 per cell, 80 per arm, 160 runs**, cap $4 (round 17: $0.0257 and $0.0094 per run without rules). Power, from the spread
of round 17's Python cells resampled (3,000 draws): a true saving of 15% is found in 88% of rounds, 10% in 44%. A test that does not hold
is therefore not evidence of no difference below about 15%.

**Test (`round20.py`, committed before the first run; refuses an incomplete round).** Context tokens of the run, on logarithms, pooled over
the two projects, arms permuted within a project, two-sided, 200,000 arrangements, seed fixed: **A: `wzpy` against `baseline`, p < 0.05.**
Guards, or no saving is claimed: `wzpy` passes at most 6 of 80 fewer than the baseline; the test also holds, in the same direction,
without the runs that named another run's temporary file or workspace, this repository or the harness, or changed an older file in
`X:\tmp`.

**Secondary, uncorrected, described only:** the rules of round 17 (timed before the first change, function time before the first change,
memory named in the report, first change in a file of the upstream fix, an edit taken back), speedup, requests, time, tool calls, output
tokens, cost, and how often an agent ran a profiler of its own before its first change.

**Validity, checked first:** no process of a run left at the end; a job report for every run; in each arm at most 5 of 80 runs with a call
of 119 s or more of a tool of the arms, no end, or a process alive 3 s after the end.

**Decision, fixed now.** Whatever comes out is published.
- A holds, wz less, guards kept: the README may say that on these two Python projects, with this model, wz used less context than no rules.
- A does not hold: the README says that no saving is shown on real Python projects either, and no further feature is added for this
  purpose before the design is reviewed again.
- A holds, wz more: the README says so.

**Rules as before.** A pilot of 4 runs (one per cell), discarded, only checks that the harness and the build work. A run cut off by the
usage limit writes no row and is run again; no outcome is looked at before all 160 rows; progress is the row count; no run is added for
any result. Files of this plan are not changed while the round runs; no other work runs on the host while it runs.
