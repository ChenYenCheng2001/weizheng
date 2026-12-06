# Agent experiment: plans and data

`results-round*.csv` holds one row per agent run (task, arm, trial, judge, tokens, cost, time). `PREREG-round*.md` is the plan of a round,
written before its first run; the analysis is `round*.py`. Numbers and limits are in [BENCHMARKS.md](../../BENCHMARKS.md).
Transcripts are not published.

| Round | What | Counts |
|---|---|---|
| 1–3 | Sonnet, contaminated by the host's personal settings | no |
| 4–6 | Haiku, wrapper scripts and hints in the prompt, not as released | no |
| 7–8 | as released, small n, no fixed plan | exploratory |
| 9 | fixed plan, stopped by a usage limit at 25 of 80 runs | partly |
| 10, 11 | fixed plans; release rule not met | yes |
| 12 | fixed plan, control arm; release rule met | yes |
| 13 | fixed plan; invalid, the control's memory command could hang | no |
| 14 | fixed plan, control repaired; no test against hyperfine holds | yes |
| 15 | fixed plan, a larger task; no test holds, not even against no rules | yes |
| 16 | fixed plan, three real projects | not run; its pilot was stopped (host out of memory) and is discarded |
| 17 | fixed plan, three real projects, prompt without any order to measure, three arms, 144 runs; replaces 16 | yes; test A (context, wz vs no rules) does not hold |
| 18 | fixed plan, round 12 repeated for the build with the fix of processes outside the job | yes; release rule not met (`hotspot` wall time) |
| 19 | fixed plan, round 18 with the release rule changed in the open after it (wall time pooled over the tasks) | yes; release rule met, v0.4.0 |
| 20 | fixed plan, the two Python projects of round 17 with Python functions in wz, 160 runs; interrupted once by low host memory and resumed | yes; test A (context) does not hold |

The pilot of a round is in `results-round*-pilot*.csv` and is never analysed (round 17 has six).
