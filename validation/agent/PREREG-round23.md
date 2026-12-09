# Round 23: plan, fixed before any run (2026-12-09)

**Question.** When a task needs several fixes, so that the agent measures, changes and measures again several times, does wz (with
its rules) let it use less context than no wz?

**Why this round.** On the real projects of rounds 17 and 20 one fix was enough: the loop of measuring and changing ran about twice,
and what wz saves per measurement had little room to add up. Round 17's lexbor task (one fix) is the one place where the wz arm used
clearly less context: recomputed with this round's analysis after the fact, −31% against no rules (95% interval −50% to −4%, p 0.043,
16 runs each; round 17 tested only the pooled three projects, so this number is not a result). This round needs three fixes.

**Seen before this plan:** rounds 1 to 20 as published, the designs of rounds 21 and 22 (not their results), round 17's lexbor runs
through this round's analysis (above), and the calibration below.

**Task `lexbor3`.** lexbor at `f3e6cb7^` (2026-11-15), the parent of three upstream fixes of quadratic time: Punycode encoding
(`f3e6cb7`), Punycode decoding (`eefba6e`), canonical ordering of the normalizer (`786d695`). A benchmark of ours
(`tasks/lexbor3/bench.c`) runs the three parts, sized so that each takes about a third of the time at the base: without any one of
the three fixes, 4x is out of reach (calibration below). Prompt `tasks/lexbor3/goal.md`: the goal (4x, same output, only `source/`,
the tests must pass), no word about measuring. Judge as for lexbor in round 17 (`real.py`): same output on the visible and hidden
runs, the project's unicode and punycode tests that passed before still pass, median of 5 interleaved runs at least 4x.

**Host, model, harness:** as rounds 21 and 22 (Windows, gcc of MSYS2, the harness of round 17, Haiku `claude-haiku-5-5`).

**Arms (2), interleaved, order rotating per trial:** `baseline` (no rules, no wz) and `wzrule` (the rehearsal archive of main at
`4d19bad`, run 48292106349, with its rules).

**Design.** 40 per arm, 80 runs, cap $8.

**Test (`round23.py`, committed before the first run; refuses an incomplete round).** **A: context tokens of the run, on logarithms,
`wzrule` against `baseline`, permutation test, two-sided, 200,000 arrangements, seed fixed, p < 0.05.** Guards, or no saving is
claimed: `wzrule` passes at most 4 of 40 fewer than the baseline; the test also holds, in the same direction, without the runs that
named another run's temporary file or workspace, this repository or the harness, or changed an older file in `X:\tmp`.

**Secondary, described only:** passes, speedup, requests, cost, time; how many of the three fixed places were changed; measurements
(calls that time the program) per run.

**Validity, checked first:** as round 21.

**Decision, fixed now.** Whatever comes out is published in `validation/RESULTS.md`.
- A holds, wz less, guards kept: the README may say that on a task that needed three fixes, with this model, wz used less context.
- A does not hold: the README says no saving is shown on a task with several fixes either.
- A holds, wz more: the README says so.

**Rules as before.** A pilot of 2 runs (one per arm), discarded. A run cut off by the usage limit writes no row and is run again; no
outcome is looked at before all 80 rows; progress is the row count; no run is added for any result. Files of this plan are not changed
while the round runs; no other work runs on the host while it runs.

## Calibration (before this plan)

`bench.c` built against lexbor with each combination of the fixes that builds (the decoding fix uses a helper that the encoding
fix adds, so it does not build alone), 5 interleaved runs, median, default size 20000, 2026-12-09, nothing else running:

| fixes | time | speedup |
|---|---|---|
| none (the task) | 1.342 s | 1.00 |
| encoding | 0.909 s | 1.48 |
| canonical ordering | 0.880 s | 1.53 |
| encoding, decoding | 0.484 s | 2.77 |
| encoding, canonical ordering | 0.457 s | 2.94 |
| all three | 0.027 s | 49.9 |

Parts at the base: encoding 0.434 s, decoding 0.424 s, canonical ordering 0.452 s. Without the encoding fix (by sums, as it cannot be
built alone): 2.88. The judge itself (`real.py verify lexbor3`, hidden outputs and tests included): the task fails at 1.0, the first
fix alone fails at 1.47 (slow), all three pass at 48.9. The output is the same in every combination.
