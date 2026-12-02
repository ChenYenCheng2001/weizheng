# Round 18: plan, fixed before any run (2026-12-02)

**Question.** Does the candidate with the fix for processes outside the job still meet the release rule of round 12?

Round 12 set the rule for a release: the candidate must beat an agent without wz and without rules on context, API requests and wall time
on both tasks, and keep its reports, passes and hidden inputs. The candidate of rounds 12 to 17 (`a7c4528`) met it. The fix
(`fc00d59`, pull request #16, found in round 17: Microsoft Store Python started by another program ran outside the job) changes the code
that observes processes on Windows, so by the rule of round 12 the test is repeated before a release that contains it. `agent/wz.md` is
unchanged.

**Seen before this plan:** rounds 1 to 17, including the results of round 12 that this repeats.

**Arms (2), interleaved, order rotating per trial, hyperfine on PATH in both:**
1. `baseline`: no wz, no rules.
2. `wzfix`: the rehearsal archive of `fc00d59` (run 46772876449), with its rules, as released.
The hyperfine arm of round 12 is left out: it is not part of the release rule.

**Design.** Haiku (`claude-haiku-5-5`, as in rounds 12 to 17), `matmul` and `hotspot` with the prompts of round 12, **n = 20 per cell,
80 runs**, cap $0.70 (round 12: $0.41 for these two arms). The judge measures with the candidate, as in round 12; both tasks are C++,
where the fix changes nothing measured.

**Analysis.** `round18.py`, committed before the first run; it refuses an incomplete round. As round 12, family A only: two-sided
permutation tests on the means, 200,000 arrangements, seed fixed, six tests (context tokens, API requests, wall time; two tasks), Holm at
0.05. **Release rule, unchanged:** (1) all six tests hold in favour of wz, (2) the stated speedup is within 30% of the judge in at least
80% of the candidate's runs in each task, (3) it passes the judge no less often than the baseline, (4) it is right on hidden inputs no
less often than the baseline, per task. Secondary, described only: speedup, memory, tool calls, cost, output tokens, behaviour.

**Validity, checked first** (as round 17): no process of a run is left at the end; every run has a job report; in each arm at most 2 of
40 runs have a call of 119 s or more of `wz` or `hyperfine`, no end, or a process alive 3 s after their end.

**Different from round 12, and why.** The harness of round 17: every run has its own temporary folders and parent folder, and finished
workspaces are moved out of sight (round 12 shared `/tmp` across runs; see BENCHMARKS). Claude Code is a later version (2.1.333). The
hidden inputs are found in the folder of finished runs (`hidden.py` looks one folder deeper when a workspace is not where round 12 kept it).

**Decision, fixed now.** Rule met: v0.4.0 may be released from this code once the user tags it. Not met: it is published as it is, no
release from this code, and the cause is looked for before anything else. A run cut off by the usage limit writes no row and is run
again; no outcome is looked at before all 80 rows; no run is added for any result.

**Known state of the host.** One process of an earlier CUDA test is stuck in the driver since 2026-12-01 and uses no CPU time. No other
work runs on the host while the round runs.
