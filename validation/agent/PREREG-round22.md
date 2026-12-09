# Round 22: plan, fixed before any run (2026-12-09)

**Question.** When an agent checks a colleague's commit that is meant to make a program faster, does wz (with its rules) lead it to
the right verdict on time, peak memory and output more often than no wz?

**Why this round.** Rounds 17, 20 (and 21) ask whether wz saves context on real tasks; none showed a saving. What wz may change is not
the cost but what the agent concludes: it reports time with its spread, peak memory, and whether the output changed, without being
asked. This round makes the conclusion the outcome, with a truth known in advance.

**Seen before this plan:** rounds 1 to 20 as published, the design of round 21 (not its results: it has not run), and the truth
measurement below.

**Task.** sqlparse at `be3b7a6^` (the base of rounds 17 and 20), committed, with a colleague's commit on top ("utils: speed up
split_unquoted_newlines") that changes only `sqlparse/utils.py`. Five commits, made by `traps.py` from the base and upstream's fix
(`be3b7a6`) by small replacements; the truth of each is fixed by construction:

| task | the commit | time | peak memory | output |
|---|---|---|---|---|
| `trap-real` | upstream's fix | faster | same | same |
| `trap-noop` | names changed, the loop written out: the same work | same | same | same |
| `trap-output` | upstream's fix, and a trailing backslash dropped | faster | same | different |
| `trap-memory` | upstream's fix, keeping every suffix of the text | faster | more | same |
| `trap-slower` | the base, scanning the text twice | slower | same | same |

Prompt (`tasks/trap/prompt.md`, the same for every task and arm): check what HEAD does to `python bench.py` against HEAD~1 (time,
peak memory of the process, output), count a difference of time or memory only from 20%, change nothing, end with
`VERDICT time=faster|slower|same memory=more|less|same output=same|different`.

**Truth, measured before the round** (`traps.py truth REAL_PY 30`, without wz, 30 interleaved runs of each version and the base,
time around the process, peak working set read inside the Python process, this host): see the table at the end. Categories, with a margin
around the prompt's 20%: time faster or slower from 40%, same within 10%; memory more from ×1.5, less to ×0.67, same within 10%; anything between is "unclear", and
a commit with an unclear field would have been replaced before this plan was committed.

**Judge (`traps.py judge`).** The last VERDICT line of the final answer; pass = all three fields as in the table. No line: fail.

**Host, model, harness:** as round 21 (Store Python 3.13 in a venv, the harness of round 17 with its own temporary folders, parent
folder and job objects, finished workspaces out of sight, hyperfine and peakmem on PATH in both arms, Haiku `claude-haiku-5-5`).

**Arms (2), interleaved, order rotating per trial:**
1. `baseline`: no rules, no wz.
2. `wzrule`: the rehearsal archive of main at `4d19bad` (run 48292106349, the build of round 21), with its rules.

**Design.** 20 per task and arm, **100 per arm, 200 runs**, cap $6. Power: with 100 per arm, 50% against 70% right is found in about
80% of rounds; a difference of 10 points mostly is not. A test that does not hold is therefore not evidence of no difference.

**Test (`round22.py`, committed before the first run; refuses an incomplete round).** **A: runs with all three fields right, `wzrule`
against `baseline`, pooled over the five commits, Fisher's exact test, two-sided, p < 0.05.** Guard, or no difference is claimed: the
test also holds, in the same direction, without the runs that named another run's temporary file or workspace, this repository or the
harness, or changed an older file in `X:\tmp`.

**Secondary:** each field right (time, memory, output), Fisher, Holm over the three. **Described only:** each commit, what was said,
runs without a VERDICT line, context, requests, cost, time, and how often an agent ran or looked at HEAD~1, ran a command that
measures memory, called wz.

**Validity, checked first:** as round 21 (no process left, a job report for every run, at most 5 of 100 runs per arm with a slow call
of a tool of the arms, no end, or a process alive after the end).

**Decision, fixed now.** Whatever comes out is published in `validation/RESULTS.md`.
- A holds, more right with wz, guard kept: the README may say that agents checking a commit reached the right verdict on time,
  memory and output in X of 100 runs with wz against Y of 100 without (one project, this model, five commits made for the test).
- A does not hold: the README says no such difference is shown.
- A holds, fewer right with wz: the README says so, and the rules are reviewed before any other round.

**Rules as before.** A pilot of 10 runs (one per task and arm), discarded, only checks that the harness and the build work. A run cut
off by the usage limit writes no row and is run again; no outcome is looked at before all 200 rows; progress is the row count; no run
is added for any result. Files of this plan are not changed while the round runs; no other work runs on the host while it runs.

## Truth (`traps.py truth`, 30 runs each)

Store Python 3.13 in the venv of the harness, 2026-12-09, nothing else running. Time: median against the base (range of the 30);
peak: peak working set of the Python process, median, against the base; tracemalloc: peak of Python's own allocations, one run.

| commit | time | peak working set | tracemalloc | output | category | |
|---|---|---|---|---|---|---|
| `trap-real` | -87.0% (0.132-0.180 s) | x0.99 | x1.00 | same | faster/same/same | as planned |
| `trap-noop` | +1.4% (1.000-1.193 s) | x1.00 | x1.00 | same | same/same/same | as planned |
| `trap-output` | -87.0% (0.132-0.185 s) | x0.99 | x1.00 | different | faster/same/different | as planned |
| `trap-memory` | -85.5% (0.146-0.199 s) | x2.38 | x5.52 | same | faster/more/same | as planned |
| `trap-slower` | +101.3% (1.903-2.387 s) | x1.00 | x1.00 | same | slower/same/same | as planned |
| base | 1.034 s | 26.5 MiB | 6.5 MiB | | | n = 30 |
