# Round 9: plan fixed before any run (2026-11-29)

**Design.** Haiku, `matmul` and `hotspot`, arms `baseline` and `wzrun`, n = 20 per cell: 80 runs. Release v0.3.0 from
GitHub (MSVC), installed, `run_release.sh` unchanged except for what the preparation below needs. Arms interleaved, order
rotates per trial. Cost cap $0.60. Data of rounds 1–8 are not pooled.

**Changes before the first run.** The tag v0.3.0 was not pushed yet, so the build is the rehearsed MSVC archive of the same
commit (`d160d04`). `run_release.sh` also excludes `~/.claude/rules/`, because wz is installed on this host; a check with
one Haiku call showed no instruction file reaching the agent, with and without that exclusion.

**Stopping.** After 80 runs, or at the cost cap, or when a run gets no reply. No runs are added for any result. Runs that
time out or fail the judge are kept as they are. If the round stops early, it is reported as it is, with the n reached.

**Primary outcomes** (wzrun against baseline, per task, two-sided permutation test on the mean, 20,000 permutations):
context tokens, API requests, wall time. Six tests, Holm correction, family-wise 0.05.

**Secondary outcomes** (reported with uncorrected p, not claimed): tool calls, cost, output tokens, speedup, pass rate,
and the first-request prefix (what the longer `agent/wz.md` costs).

**Report quality** of the agent's final message, scored by a script from the text (`report_quality.py`), not by a model.
The same script for both arms; the prompt asks both to report. Per run:

| Item | Rule |
|---|---|
| speedup | states a speedup (`12x`, `12×`, `12 times`, `N% faster`, or a before/after time pair that gives one) |
| speedup correct | the stated speedup is within ±30% of the judge's (listed, not counted) |
| memory | mentions memory or RSS with a number, or says it was not measured |
| output | says the output or checksum is identical or within tolerance |
| spread | states variation or the number of repetitions |
| not observed | says what was not measured, or names a limit of the measurement |

Outcome: the share of runs per item and the mean number of items (0–5, without `speedup correct`), permutation test,
secondary. `speedup correct` is against wz's own clock (program start to exit), while an agent without wz times the shell
too; it favours wzrun and shows only whether the two clocks agree. The rules were tried on round 8, whose result
(wzrun higher) was seen before this round.

**Known limits, accepted in advance.** Two small tasks, one model, one host. Desktop in use, so wall time includes other
load, equally for both arms by interleaving. The judge measures with wz in both arms. A script cannot see whether an
explanation is true; only `speedup correct` is checked against a measurement.
