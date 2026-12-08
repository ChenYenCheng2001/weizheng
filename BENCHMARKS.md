# Benchmarks

One host: Windows 11, 16 logical CPUs, RTX 3060 Ti; Linux numbers are from WSL2 (Ubuntu 24.04, GCC 13) on the same machine. Every run of a round is included. Plans written before the runs, analysis scripts and the rows of the runs (without transcripts) are in [validation/agent](validation/agent/README.md); which rounds count is listed there.

## Agents with and without wz

**Tasks.** `matmul`: at least 3× faster, peak memory within +10%. `hotspot`: at least 5× faster, identical output. `pipeline` (round 15 only): seven files, 220 lines, at least 4× faster, byte-identical output, the prompt names no file. All three are by wz's side. Round 17 uses three open-source projects instead (below). Claude Code runs headless; arms are interleaved. An independent script rebuilds the result, checks the output, and measures speedup and memory.

### Round 20: Python functions on the two Python projects of round 17; no saving shown

Windows, Haiku, 160 of 160 runs, [plan](validation/agent/PREREG-round20.md) and [analysis](validation/agent/round20.py) fixed before the first run, $2.49 (pilot of 4 runs, discarded, $0.05). `sqlparse` and `markdown` as in round 17 (goal only, no word about measuring), Store Python 3.13 in a venv. Arms: no rules and no wz, against the v0.4.0 build (`921d145`) with its rules; hyperfine and `peakmem` on `PATH` in both. Every file of the plan had the same hash at the start and at the end. Rows: [results-round20.csv](validation/agent/results-round20.csv).

**Valid:** no process left, a job report for every run, no run stopped by a limit; a call of 119 s or more in 2 and 2 runs. All 160 passed the judge. **Interrupted once:** after 4 rows the host ran short of memory (other programs were open, which the plan rules out) and the runner was stopped; the fifth run, cut off, wrote no row. The round resumed after those programs were closed, from the row count, as the plan allows for a cut-off run.

| Context tokens (primary, pooled, logarithms) | wz vs no rules | 95% bootstrap interval | p |
|---|---|---|---|
| **A** | −4.2% | −11.7% to +3.8% | 0.33 |

**A does not hold.** Without the two runs that shared a workspace or changed an older file in `X:\tmp` (one per arm): −4.7%, p 0.26. By the decision fixed before the run, no saving is shown on real Python projects either, and no further feature is added for this purpose before the design is reviewed again.

- Described only, by task (wz against no rules): `sqlparse` context −0%, requests +3%, time −6%; `markdown` context −11%, requests −8%, time −16%. Speedups the same (8.6× and 8.3–8.4×).
- **wz did replace the agent's own profiler, and that did not show as a saving.** Runs that ran a profiler of their own before their first edit of a file other than the benchmark (counted afterwards by a text match on the transcripts; every match was `cProfile`): `sqlparse` 40/40 without wz, 14/40 with; `markdown` 40/40 and 0/40. In round 17 the wz arm had 16/16 on both.
- Memory in the final answer: 2/40 and 1/40 without wz, 40/40 and 39/40 with. Timed before the first change, function time before the first change, first change in a file of the upstream fix: equal in both arms.

### Round 19: the release test with the rule changed in the open; met

Windows, Haiku, 80 of 80 runs, [plan](validation/agent/PREREG-round19.md) and [analysis](validation/agent/round19.py) fixed before the first run, $0.42. The v0.4.0 build (`921d145`) against no wz and no rules, on `matmul` and `hotspot` with the prompts of round 12. **The rule was changed after round 18, before this round:** four tests of context and requests, and one of wall time pooled over the two tasks, Holm over the five (the plan gives the reason, and that both earlier rounds would meet it). Every file of the plan had the same hash at the start and at the end. The runner removed the folder of the host's installed wz from `PATH`, as the harness refuses to run while the baseline could see it; no file of the plan changed. Rows: [results-round19.csv](validation/agent/results-round19.csv).

**Valid:** no process left, a job report for every run, no slow or unended run. All 80 passed the judge and were right on every hidden input.

| Mean of 20 | no wz | wz | change | 95% bootstrap interval | Holm p |
|---|---|---|---|---|---|
| `matmul` context tokens | 167,276 | 96,020 | −42.6% | −48.3% to −36.0% | 0.00002 |
| `hotspot` context tokens | 137,521 | 90,395 | −34.3% | −40.3% to −27.7% | 0.00002 |
| `matmul` API requests | 8.2 | 5.2 | −36.8% | −42.3% to −30.7% | 0.00002 |
| `hotspot` API requests | 7.5 | 4.8 | −34.9% | −40.4% to −29.0% | 0.00002 |
| wall time, both tasks (geometric) | | | −39.5% | −47.1% to −30.6% | 0.00002 |

**The release rule is met**, all its parts: five tests hold; stated speedups agree with the judge in 18/20 (`matmul`) and 19/20 (`hotspot`) runs with wz, 18/20 and 1/20 without; passes and hidden inputs equal. v0.4.0 is released from this build.

- Described only: wall time `matmul` 98.5 s to 50.2 s (−49%), `hotspot` 44.8 s to 29.9 s (−33%). Speedups the same (13.4× and 14.2×; 59.9× and 61.6×). Agents without wz ran the program on other inputs in 19/20 `hotspot` runs, with wz in 6/20.

### Round 18: the release test repeated for the fix; five of six tests hold, `hotspot` wall time does not

Windows, Haiku, 80 of 80 runs, [plan](validation/agent/PREREG-round18.md) and [analysis](validation/agent/round18.py) fixed before the first run, $0.41. The build with the fix for processes outside the job (`fc00d59`) against an agent without wz and without rules, on the two tasks of round 12 with their prompts, in the harness of round 17. Every file of the plan had the same hash at the start and at the end. Rows: [results-round18.csv](validation/agent/results-round18.csv).

**Valid:** no process left, a job report for every run, no slow or unended run. All 80 passed the judge and were right on every hidden input.

| Mean of 20 | no wz | wz | change | 95% bootstrap interval | Holm p |
|---|---|---|---|---|---|
| `matmul` context tokens | 170,735 | 91,773 | −46.2% | −53.6% to −37.7% | 0.00003 |
| `hotspot` context tokens | 145,184 | 91,463 | −37.0% | −43.9% to −29.3% | 0.00003 |
| `matmul` API requests | 8.2 | 5.0 | −39.4% | −46.0% to −31.9% | 0.00003 |
| `hotspot` API requests | 8.0 | 5.0 | −37.7% | −43.9% to −31.0% | 0.00003 |
| `matmul` wall time | 116.5 s | 54.9 s | −52.9% | −72.1% to −25.0% | 0.00003 |
| `hotspot` wall time | 35.2 s | 29.1 s | −17.3% | −36.1% to +5.9% | **0.17** |

**The release rule is not met**, as all six tests have to hold. By the decision fixed before the run, no release is made from this code, and the result is published as it is. The other three parts of the rule are met: stated speedups agree with the judge in 20 of 20 runs of both tasks (no wz: 20 and 0 of 20), and passes and hidden inputs are equal.

- **Why `hotspot` time, as far as can be seen (across rounds, so an indication):** the wz arm took about the same as in round 12 (mean 29.1 s against 27.7 s, median 22.5 s against 23.5 s). The arm without wz took less: 35.2 s against 45.1 s, median 29.0 s against 31.0 s; round 12 had two runs of 124 and 152 s, which its text named as part of that result. The fix changes nothing on these programs: its note did not appear in any run. So the `hotspot` wall time of round 12 is not shown to be repeatable.
- **One `matmul` run without wz took 776 s**; the `matmul` time test holds with or without it as the interval shows.
- Secondary, uncorrected: tool calls 7.95 to 4.45 and 7.45 to 4.9, cost −43% and −20%, output tokens −50% and −26%. `wz --help` was read in 11 of 40 wz runs.

### Round 17: valid, no saving shown on three real projects

Windows, Haiku, 144 of 144 runs, [plan](validation/agent/PREREG-round17.md), amended after its six discarded pilots and fixed before the first run, [analysis](validation/agent/round17.py) likewise. The prompt gives the goal and the constraints only: it names no slow file and does not ask to measure. Every file of the plan had the same hash at the start and at the end. Rows: [results-round17.csv](validation/agent/results-round17.csv), $3.25 in total. The judge uses a plain timer and the project's tests, not wz.

**Tasks:** the parent of an upstream speed fix in `sqlparse` (Python), `Python-Markdown` (Python) and `lexbor` (C), at least 4× faster with the same output and passing tests. **Arms, 48 runs each:** no rules and no wz; hyperfine with [tuned rules](validation/agent/rules-hyperfine-tuned2.md); wz with its rules, as released (the v0.4.0 candidate of rounds 12 to 15). hyperfine and `peakmem` on `PATH` in every arm.

**Valid:** no process left, a job report for every run, no run stopped by a limit; a call of 119 s or more of a tool of the arms in 0, 1 and 0 runs (no rules, hyperfine, wz; at most 3 allowed), any call of 119 s or more in 6, 3 and 4. No run named a temporary file of an earlier run, or another run's workspace.

| Context tokens (primary) | wz vs control | 95% bootstrap interval | p |
|---|---|---|---|
| **A: no rules, no wz** | −5.0% | −19.5% to +11.2% | 0.57 |
| **B: hyperfine, tuned rules** (not tested, as A does not hold) | −9.4% | −19.8% to +2.4% | (0.13) |

**Test A does not hold, so no saving is claimed**, and by the rule fixed before the run no feature is added before the design has been reviewed. A saving of up to about 20%, or a cost of up to about 11%, fits these data. The spread was larger than in round 15, so a true saving of 15% had a chance of about 50% to be found (from the interval of A), not the 88% of the plan.

| Geometric mean | no rules | hyperfine | wz | wz vs no rules | wz vs hyperfine |
|---|---|---|---|---|---|
| `sqlparse` context | 398,498 | 449,015 | 409,122 | +3% | −9% |
| `markdown` context | 205,831 | 253,089 | 249,243 | +21% | −2% |
| `lexbor` context | 1,067,784 | 887,229 | 735,845 | −31% | −17% |

| Median | no rules | hyperfine | wz |
|---|---|---|---|
| `sqlparse` time, requests | 138 s, 11 | 133 s, 13.5 | 131 s, 13 |
| `markdown` time, requests | 60 s, 9 | 76 s, 10 | 82 s, 10 |
| `lexbor` time, requests | 247 s, 23.5 | 198 s, 19 | 182 s, 17 |
| mean cost: `sqlparse`, `markdown`, `lexbor` | $0.0257, $0.0094, $0.0430 | $0.0212, $0.0109, $0.0324 | $0.0204, $0.0112, $0.0292 |

Single projects were not tested. The three differ in direction, so a saving on `lexbor` (the only C task, where wz names the slow function) or a cost on `markdown` would each need a round of its own.

- **No difference in the result:** the judge passed all 48 runs of every arm. Mean speedups were 8.2, 8.1 and 8.3 (`sqlparse`), 8.2, 8.0 and 8.2 (`markdown`), 120, 119 and 120 (`lexbor`). One known slow place each: the tasks cannot show that a tool makes the result better, as all agents found it.
- **Agents measure without being told to.** All 48 runs of every arm timed the program before the first change of a library file, and the first change touched a file of the upstream fix in all 143 runs where the rules saw one (one hyperfine run changed the file in a way they do not know; it passed). An earlier README said that coding agents guess what is slow: this round does not support that, and the line is gone.
- **Function-level time before the first change**, by fixed rules: 43, 46 and 48 of 48 (no rules, hyperfine, wz). Only `lexbor` differs: 11, 14 and 16 of 16.
- **wz measured the wrong process on both Python tasks, found after the result.** The Python of this host is the Microsoft Store package, run from a virtual environment. Windows starts a packaged program outside the job object of the program that starts it, so wz saw only the launcher: CPU 0.022 s (median) in runs of 1.1 and 1.5 s, peak memory 12.8 MiB, one to three samples for hot functions, and no `?`. This holds for all 32 wz runs on Python. `peakmem` of the hyperfine arm has the same fault (12.8 MiB). Wall time, output comparison, the judge and the test above are not affected, but the arm is worse than a correct wz would be, by an unknown amount. Reproduced: Store Python from a venv, from `sh -c` and from `py`; not with Python from python.org or uv, and not when wz starts Store Python itself. Versions up to the v0.4.0 candidate have it.
- **Memory mentioned in the report:** 1, 47 and 44 of 48, by a text rule. On the Python tasks (31 and 28 of these) it was the memory of the launcher, "12.8 MiB, no change", so the agents passed a wrong number on. The hyperfine rules make agents mention memory too, so mentioning it is not special to wz.
- **wz replaced the profiler only where it saw the program (post hoc).** Before their first change agents ran cProfile in 16 of 16 runs of every arm on both Python tasks, so there wz came on top. On `lexbor`, where it named the function, agents ran gprof in 10, 12 and 2 of 16 runs (no rules, hyperfine, wz). This fits the direction of the context in the table, but was not tested.
- **An edit taken back:** 0 of 144.
- **The text rules were checked after the result.** The rule for "timed" also matches a lookup such as `which hyperfine`, and the rule for "profiled" `which gprof`. Without lookups (counted after the result, not the planned rule), timed stays 48 of 48 in every arm, and function time on `lexbor` becomes 10, 12 and 16 of 16.
- **One outlier:** one `sqlparse` run without rules used 3.29 million tokens. The arithmetic means of `sqlparse` (−24% against no rules) rest on it; the test uses logarithms.
- **Limits:** three projects, one slow place each, two of them in Python, whose functions wz does not show (with a Python it can observe it shows those of the interpreter); one model (Haiku), one host, Windows; a fix and its test data written upstream; tasks picked by wz's side; n = 16 per cell was chosen for pooled tests.

### Shared temporary folders: a fault of the agent rounds, found on 2026-12-01

Every run has its own workspace, but agents also write to `/tmp`, which Git Bash keeps for all runs of a host. So a run can meet what an earlier run left there, and the runs of a round are not fully independent. Runs of 20 that named a temporary file or folder that an earlier run of the round had named, from the transcripts ([outside.py](validation/agent/outside.py)):

| | no rules | hyperfine | wz |
|---|---|---|---|
| round 12 `hotspot` | 18 | 18 | 15 |
| round 12 `matmul` | 11 | 15 | 19 |
| round 14 `hotspot` | - | 18 | 11 |
| round 14 `matmul` | - | 14 | 18 |
| round 15 `pipeline` | 16 | 11 | 17 |

Most are a copy of the original under an obvious name (`/tmp/scan_orig.cpp`), which the run writes before it reads it. Text rules listed the reads of temporary files that a run had not written itself in these 260 runs, and each was looked at: none shows a solution of another run. Four runs lost a call or more to a leftover: two without rules (a folder where the file should go), one with hyperfine (a stray source file, of which it read 20 lines: timing code of another run) and one with wz (a stray source file). The rules can miss a read. The judge does not use these folders. The effect on cost is not known; no result is changed. Rounds 1 to 11 and 13 were not examined. From round 17 on every run has temporary folders of its own and finished workspaces are out of sight; in round 17 no run named such a folder.

### Round 15: valid, on a larger task no difference holds, not even against no rules

Windows, Haiku, 60 of 60 runs, [plan](validation/agent/PREREG-round15.md) and analysis fixed before the first run, the same v0.4.0 candidate and the same hyperfine arm as round 14, on `pipeline`. Agents without rules also had hyperfine and `peakmem` on `PATH`. One pilot run per arm, discarded as declared. The rows are in [results-round15.csv](validation/agent/results-round15.csv).

**Valid:** no process was left running, no run has a tool call of 60 s or more or lacks an end. Passed the judge and right on every hidden input (10 sizes): all 60.

| Mean of 20 | control | wz | wz vs control | 95% bootstrap interval | p | p × 6 |
|---|---|---|---|---|---|---|
| **no rules:** context tokens | 275,846 | 236,821 | −14% | −27% to +1% | 0.067 | 0.40 |
| API requests | 11.35 | 9.7 | −15% | −25% to −3% | 0.020 | 0.12 |
| wall time | 100.6 s | 88.9 s | −12% | −23% to +1% | 0.081 | 0.48 |
| **hyperfine, tuned rules:** context tokens | 272,648 | 236,821 | −13% | −27% to +3% | 0.12 | 0.71 |
| API requests | 10.8 | 9.7 | −10% | −21% to +3% | 0.14 | 0.85 |
| wall time | 84.3 s | 88.9 s | +5% | −9% to +21% | 0.49 | 1 |

**No test holds after Bonferroni, so no claim is made.** The savings of round 12 (−37% to −54% against no rules, on two single-file tasks) do not show here: the intervals allow anything from about none to about a quarter. Against hyperfine, wall time leans the other way.

- **Secondary, uncorrected:** cost $0.0108, $0.0109 and $0.0098 (no rules, hyperfine, wz); tool calls 13.1, 11.9 and 11.0; output tokens 9,017, 8,490 and 7,866; speedups 14.0, 10.9 and 13.3 (wz against hyperfine p = 0.050); peak memory ratio 1.118, 1.075 and 1.117 (hyperfine lower, p = 0.014).
- **Stated speedups within 30% of the judge:** 14, 17 and 20 of 20. The judge measures with wz, as the wz agents do, so this is agreement with the judge, not accuracy.
- **Checking less, again:** agents ran the program on other inputs in 20, 12 and 15 of 20 runs, 2.4, 0.7 and 1.2 times per run.
- **7 of 20 wz runs read `wz --help`.**
- **Limits:** one task by wz's side, synthetic, one slow place; one model (Haiku), one host, Windows; still not a real project; n = 20 was not chosen for differences this small.

### Round 14: valid, wz is not shown to need less than hyperfine with rules tuned for it

Windows, Haiku, 80 of 80 runs, plan and analysis fixed before the first run, the v0.4.0 candidate of rounds 12 and 13 against hyperfine 2.0.0 with [tuned rules](validation/agent/rules-hyperfine-tuned2.md): 3 runs per measurement, `cmp`, and [`peakmem`](validation/agent/peakmem.cpp) for peak memory, which hyperfine does not give on Windows. The rules and `peakmem` are by wz's side; `peakmem` is not an existing tool, so this control had help. It is the round 13 control with the hanging command replaced; a pilot of 4 runs, discarded as declared, only looked for breakage.

**Valid:** no process was left running, no run in either arm has a tool call of 119 s or more or lacks an end. Passed the judge: 20 of 20 in every cell; right on every hidden input: all 80.

| Mean of 20 | hyperfine, tuned rules | wz | wz vs hyperfine | 95% bootstrap interval | p | Holm |
|---|---|---|---|---|---|---|
| `matmul` context tokens | 90,110 | 77,597 | −14% | −23% to −4% | 0.012 | 0.073 |
| `matmul` API requests | 5.0 | 4.3 | −12% | −21% to −3% | 0.035 | 0.17 |
| `matmul` wall time | 47.8 s | 48.5 s | +1% | −8% to +13% | 0.84 | 1 |
| `hotspot` context tokens | 101,151 | 89,031 | −12% | −22% to −1% | 0.044 | 0.18 |
| `hotspot` API requests | 5.5 | 4.8 | −12% | −21% to −2% | 0.045 | 0.18 |
| `hotspot` wall time | 35 s | 34 s | −3% | −29% to +31% | 0.85 | 1 |

**No test holds after Holm, so no claim is made.** Context and requests lean to wz in all four rows and wall time does not; a real difference of about 10% is neither shown nor excluded.

- **Secondary, uncorrected (round 14 only):** tool calls `matmul` 5.2 to 4.35, `hotspot` 5.8 to 5.15 (p < 0.03); output tokens −18% and −18%; cost −12% and −10%. None of these was corrected.
- **The result does not differ.** `matmul` speedups 9.0 and 8.6 (p = 0.5), `hotspot` 50 and 51; speedups of 11× or more on `matmul`: 1 and 2 of 20. Stated speedups within 30% of the judge: `matmul` 19 and 19 of 20, `hotspot` 20 and 20.
- **What it says about round 12 (a comparison across rounds, so an indication):** the mean context of the tuned hyperfine agents, 90,110 (`matmul`) and 101,151 (`hotspot`), is close to the 78,000 and 89,000 of wz here, and far below the 171,842 and 135,443 of agents without rules in round 12. So Round 12's gap to its own hyperfine arm (50% and 32%) probably owes much to rules that did not fit the tool (10 default runs, no memory metric, no `cmp`).
- **Agents with hyperfine check more:** other inputs in 11 of 20 `hotspot` runs against 5 with wz (3 and 0 of 20 on `matmul`). They compare outputs themselves in all 40 runs; wz prints whether output is identical, so its agents rarely do.
- **12 of 40 wz runs read `wz --help`**, mostly in a call that also reads the source. Every hyperfine run used `peakmem`.
- **Limits:** two small tasks, one model (Haiku), one host, Windows only; the tasks ask for what wz prints; the control is by wz's side; n = 20 was not chosen for differences this small.

### Round 13: invalid, the control was broken by its own rules

Windows, Haiku, 80 of 80 runs, the v0.4.0 candidate against hyperfine with rules [tuned for it](validation/agent/rules-hyperfine-tuned.md) (3 runs, a command for peak memory, `cmp`), plan fixed before the first run. **It shows nothing about wz or hyperfine, and no claim is made from it.**

The memory command that wz's side wrote for the hyperfine agents never ends when PowerShell does not find the program, as with a Git Bash path such as `/tmp/…`. It had only been tried on a program that exists. 19 tool calls with it took 60 s or more (6,511 s in all), 2 runs hit the 20-minute limit, and two such loops were still using a core each when the round ended, from 04:22 and 04:43, so the wall times of both arms after that are disturbed too. Nobody saw it before the end because outcomes are not looked at while a round runs.

As planned, the analysis would have let this page say that wz needs less in four of six tests: context (`matmul` −24%, `hotspot` −37%), `hotspot` requests (−35%) and wall time (−93%). `matmul` requests (−18%, p = 0.055) and wall time (p = 0.077) do not hold. The hanging command costs the hyperfine agents time, requests and context, so none of the four counts. Passed the judge: 20 of 20 in every cell. Right on every hidden input: all 79 runs that can be checked (one that hit the limit left no final record). Speedups of 11× or more on `matmul`: 6 of 20 in both arms.

Since then, `health.py` looks for such breakage, the control is tried on failing cases first, and a round that fails it makes no claim.

### Round 12: plan fixed before the first run, with a control arm, release rule met

Windows, Haiku, 120 of 120 runs, no interruption, every run passed the judge and is right on every hidden input (9 sizes for `hotspot`, 10 for `matmul`). Three arms, the same prompt, hyperfine 2.0.0 installed in every arm: nothing (no wz, no rules); hyperfine with [rules like wz's](validation/agent/rules-hyperfine.md); the v0.4.0 candidate. 20 runs per cell, planned from a power estimate on round 11. Two families of six tests, each corrected with Holm: wz against nothing decides the release, wz against hyperfine decides what this page may say.

| Mean of 20 | nothing | hyperfine with rules | wz | wz vs nothing | wz vs hyperfine |
|---|---|---|---|---|---|
| `matmul` context tokens | 171,842 | 167,834 | 83,135 | −52% | −50% |
| `matmul` API requests | 8.2 | 8.3 | 4.6 | −44% | −44% |
| `matmul` wall time | 107 s | 179 s | 49 s | −54% | −72% |
| `hotspot` context tokens | 135,443 | 125,617 | 85,121 | −37% | −32% |
| `hotspot` API requests | 7.5 | 6.6 | 4.7 | −38% | −30% |
| `hotspot` wall time | 45 s | 50 s | 28 s | −39% | −44% |

All twelve hold after Holm (wz vs nothing: p ≤ 0.00003, `hotspot` wall time p = 0.028; wz vs hyperfine: all p ≤ 0.0005). `hotspot` wall time is skewed: medians 31, 45 and 24 s.

- **hyperfine with rules against nothing:** no difference in context or requests; `matmul` wall time +68% (Holm 0.024); the other wall time not significant. It did make the stated speedups on `hotspot` right (20 of 20 against 1).
- **Do not read the wall-time gap to hyperfine as a tool comparison.** hyperfine's default runs a program at least 10 times (10 in 54 of the 57 `matmul` benchmarks whose count was printed; up to 163 on the fast `hotspot`), wz `--repeat auto` ran the slow `matmul` 4 times, plus one sampled run, and the fast one 10 times. Tool calls with hyperfine in them, builds included, took 102 of the 179 s of a `matmul` run; calls with `wz run` took 30 of 49 s (post hoc, `time_split.py`). The rules are by wz's side and `hf`'s could be better. Round 14 repeats it with rules tuned for hyperfine: wz is not shown to need less in any of six tests, and no difference in wall time is shown. This page claims no advantage over an agent set up that way.
- **Long calls (post hoc, `health.py`, `sensitivity12.py`):** tool calls of 60 s or more: 8 in `matmul` with hyperfine (1,099 s; some are PowerShell memory scripts the agents wrote, which hung until a timeout), 3 in the runs with nothing (303 s; two are the slow program on inputs up to 2,000,000, one a measuring script that hit the limit), 0 with wz. Without them, against nothing: `matmul` 101 s to 49 s (−51%, p < 0.0001), **`hotspot` 36 s to 28 s (−23%, p = 0.062)**. On ranks instead of means, `hotspot` p = 0.002. So the planned `hotspot` wall-time result rests partly on two long runs; the other five tests against nothing do not involve time or are not sensitive to it.
- **Both tasks ask for what wz prints** (memory in `matmul`, identical output in `hotspot`), which favours it; hyperfine has no memory metric on Windows, so agents wrote PowerShell.
- **Stated speedups:** within 30% of the judge on `matmul` in 17 of 20 runs with wz, 16 of 20 with nothing, 14 of 20 with hyperfine; on `hotspot` in 19, 1 and 20 of 20.
- **wz does not make the result better.** `matmul` speedups: 11.0, 11.2 and 9.0 (p = 0.15); medians 8.9, 9.0 and 8.7. The mean differs because a few agents without wz go much further: in rounds 9–12 together, `matmul` runs reached 11× or more in 13 of 47 without wz and 6 of 66 with it (Fisher p = 0.012), 13× or more in 10 and 4 (p = 0.021), 15× or more in 9 and 3 (p = 0.026). Post hoc, pooled over rounds and wz versions, three limits tried, all shown (`speedup_tails.py`). Every run met the task's target.
- **It checks less:** agents ran the program on other inputs in 17 of 20 `hotspot` runs with nothing, 13 with hyperfine, 5 with wz; compared outputs in 18, 17 and 8.
- **Corrected by round 14:** this page said that the rules text alone does not explain the saving, because hyperfine with rules of the same kind was no cheaper than nothing. Rules better fitted to hyperfine come close to wz, so much of the saving probably comes from telling an agent how to measure, not from wz.

### Round 11: plan fixed before the first run, release rule not met

Windows, Haiku, 60 of 60 runs, no interruption, every run passed the judge. As round 10, with a changed candidate (hot functions measured in a separate run, `--repeat auto` stops earlier). The release rule was loosened before this round, because round 10 had failed it: the candidate no longer had to be as fast as v0.3.0, but the speedups an agent states had to agree with the judge.

**Not met:** five of the six tests against no wz hold, `hotspot` wall time does not (p = 0.07). The candidate is not released.

| Mean of 10 | without wz | candidate | | Holm | v0.3.0 |
|---|---|---|---|---|---|
| `matmul` context tokens | 149,985 | 76,943 | −49% | 0.0003 | 78,947 |
| `matmul` API requests | 7.5 | 4.3 | −43% | 0.0007 | 4.4 |
| `matmul` wall time | 81 s | 46 s | −43% | 0.0007 | 35 s |
| `hotspot` context tokens | 139,392 | 82,253 | −41% | 0.0007 | 66,069 |
| `hotspot` API requests | 7.6 | 4.5 | −41% | 0.0007 | 3.7 |
| `hotspot` wall time | 41 s | 28 s | −34% | 0.070 | 18 s |

- **Stated speedups:** `matmul` 9 of 10 agree with the judge within 30% (v0.3.0: 2 of 10, without wz: 9 of 10); `hotspot` 10 of 10 (v0.3.0: 10, without wz: 0). Measuring hot functions in a separate run fixed what round 10 found.
- **Part of the time is checking less.** In `hotspot`, agents without wz ran the original program on other, larger inputs in 9 of 10 runs (14.5 s per run); with v0.3.0 in 0 of 10, with the candidate in 3 of 10 (4.1 s). Without that time, 26.9 s without wz and 23.4 s with the candidate. It decides much of the noise: one such check took up to 48 s. The same in rounds 9 and 10 (6 of 6 and 9 of 10 runs without wz, 0 of 6 and 0–1 of 10 with it). Resampling this round, 10 runs per cell find the difference in 49% of draws.
- **What it did not cost:** all 60 finished programs of this round, the 60 of round 10 and the 25 of round 9 are right on inputs nobody asked for (9 sizes for `hotspot`, 10 for `matmul`; `validation/agent/hidden.py`). The tasks are easy.
- **Not settled at the time:** agents with rules and an existing tool (hyperfine) had not been compared with wz. Round 12 does that.

### Round 10: plan fixed before the first run, release rule not met

Windows, Haiku, 60 of 60 runs, no interruption, every run passed the judge. Three arms, n = 10 per cell: no wz, v0.3.0 as released, and a candidate for v0.4.0 (not released) whose verdicts follow asv's rule and which repeats a command up to 10 times instead of 3. The plan, the analysis script and the rule for releasing it were fixed before.

**The candidate is not released.** It had to be no slower than v0.3.0 (95% interval of the mean wall time not wholly above +15%), and it was slower: `matmul` 34.9 s to 55.5 s (+59%, interval +50% to +69%), `hotspot` 18.0 s to 28.1 s (+56%, +38% to +75%). Of the extra 20.6 s in `matmul`, 20.4 s are repetitions of the slow program; in `hotspot`, 6.7 s of 10.1 s.

| Mean of 10 | without wz | candidate | | Holm | v0.3.0 |
|---|---|---|---|---|---|
| `matmul` context tokens | 173,683 | 77,066 | −56% | 0.00006 | 77,027 |
| `matmul` API requests | 8.3 | 4.3 | −48% | 0.0002 | 4.3 |
| `matmul` wall time | 83 s | 56 s | −33% | 0.0001 | 35 s |
| `hotspot` context tokens | 140,238 | 81,541 | −42% | 0.0002 | 71,247 |
| `hotspot` API requests | 7.7 | 4.5 | −42% | 0.0002 | 4.0 |
| `hotspot` wall time | 35 s | 28 s | −19% | 0.044 | 18 s |

Candidate against no wz: two-sided permutation test on the means, all arrangements, Holm over the six. Context and requests against v0.3.0: no worse in `matmul`; in `hotspot` the intervals are too wide to tell (context −7% to +40%).

- **Stated speedups in `matmul` are wrong with wz.** Those the agent states agree with the judge within 30% in 1 of 10 runs, in both wz arms, and in 10 of 10 without wz: 10× to 16× against about 8×. The cause is in wz, see [Overhead](#overhead). In `hotspot` 10 of 10 agree with wz (both arms) and 1 of 10 without. Judged speedups, which all arms share, are measured without the part that causes it and do not differ significantly (`matmul` 8.5× without wz, 8.3× v0.3.0, 8.1× candidate; `hotspot` 50×, 50×, 48×).
- Two small tasks, one model, one machine, in use by its owner.

### Round 9: plan fixed before the first run

Windows, Haiku, the release archive of v0.3.0, rehearsed before the tag: `wz run` in the shell against no wz, set up as in round 8. The plan (20 runs per cell, six primary outcomes, Holm correction) was written down before the first run. **A usage limit stopped it after 25 of 80 runs:** n = 6 per cell, 7 for `matmul` without wz, whose last run the limit cut off; it counts as failed and is kept. No run was added or dropped. The other 24 passed the judge.

| Mean | without wz | with wz | | p | Holm |
|---|---|---|---|---|---|
| `matmul` context tokens | 143,327 | 74,001 | −48% | 0.009 | 0.028 |
| `matmul` API requests | 7.1 | 4.2 | −42% | 0.012 | 0.028 |
| `matmul` wall time | 123 s | 37 s | −70% | 0.013 | 0.028 |
| `hotspot` context tokens | 146,609 | 71,951 | −51% | 0.004 | 0.022 |
| `hotspot` API requests | 8.0 | 4.0 | −50% | 0.004 | 0.022 |
| `hotspot` wall time | 46 s | 19 s | −60% | 0.002 | 0.013 |

Two-sided permutation test on the means, all arrangements. Without the cut-off run all six Holm values are 0.013.

- **The speedups:** `matmul` 15.7× without wz, 11.0× with it (p = 0.35; 18.1× and p = 0.15 without the cut-off run). `hotspot` 57.4× and 55.1× (p = 0.71). Both tasks were met in every finished run, but part of the time saved in `matmul` may be optimization not done.
- Secondary, not corrected: tool calls −31% (p = 0.051) · −38% (0.002), cost −48% (0.014) · −28% (0.004), output tokens −55% (0.013) · −33% (0.002).
- The speedup an agent states agrees with the judge within 30% in 50% of the wz runs of `matmul` (without wz 86%) and in 100% of `hotspot` (without wz 0%). For `matmul`, round 10 found the cause in wz: sampling for hot functions changes the time of what it measures ([Overhead](#overhead)). An earlier version of this line explained the difference by how agents without wz time the shell; that can matter in `hotspot`, not in `matmul`.
- Two small tasks, one model, one machine, in use by its owner.

### Round 8: as released

Windows, Haiku, n = 5 per cell, 30/30 passed. wz is installed and on `PATH`. The prompt is the task alone, the same for every arm. No personal settings, plugins, instructions or memory are loaded.

Change against an agent without wz, mean of 5 (matmul · hotspot):

| How the agent uses wz | API requests | Tool calls | Context tokens | Cost | Wall time |
|---|---|---|---|---|---|
| `wz run` in the shell, with the agent text in `CLAUDE.md` | −49% · −30% | −41% · −24% | −56% · −29% | −51% · −10% | −59% · −36% |
| MCP server | −41% · −27% | −22% · −21% | −46% · −22% | −43% · −10% | −56% · −50% |

- Which of these can be told from chance with 5 runs per cell? Permutation test of `wz run` against the baseline, not corrected for several comparisons. Above p = 0.05, do not rely on the difference:

| p, matmul · hotspot | API requests | Tool calls | Context tokens | Cost | Wall time |
|---|---|---|---|---|---|
| Round 8 | 0.008 · 0.032 | 0.007 · **0.071** | 0.008 · 0.033 | 0.007 · **0.39** | 0.007 · **0.099** |
| Round 7 | 0.016 · 0.016 | **0.12** · **0.056** | 0.008 · 0.015 | 0.007 · **0.12** | 0.007 · 0.015 |

- `wz run` against MCP: less context in all four cells of rounds 7 and 8, significant only for matmul in round 7.
- The speedups reached do not differ significantly.
- The agent text (now `agent/wz.md`) was in the README; its sentence about building was reworded after this round, because one run put the build inside the measurement.
- Two small tasks, one model, one host. Read the numbers as indications.

Round 7 used the same setup, with a snippet that named the build and run commands and a Windows build without hot functions. Context tokens: −44% · −34% for `wz run`, −26% · −28% for MCP. 30/30 passed.

Reproduce with `validation/agent/run_release.sh`. `validation/agent/context_trace.py` attributes context tokens to individual API requests.

### Why context follows API requests

Each request sends the whole prefix again (system prompt, tool definitions, task). In rounds 2–5 that was 83–89% of all context tokens, and context correlates with the number of requests at 0.99 (52 runs of rounds 1–5). A tool saves context when it saves requests. The MCP server spends one step per run on loading its tool definitions.

### Rounds 2–5: history

The wz arm used MCP, on Linux programs through wrapper scripts, with hints in the prompt. For Sonnet, a personal instruction sent shell commands to the background in both arms; the baseline spent many requests waiting for them. Do not read these rounds as the effect of wz alone. Round 1 ran before several fixes.

| Round | Model | n per task | Passed | API requests | Tool calls | Context tokens | Wall time |
|---|---|---|---|---|---|---|---|
| 2 | Sonnet | 2 | 8/8 | −41% · −45% | +5% · +9% | −40% · −46% | −39% · −50% |
| 3 | Sonnet | 3 | 12/12 | −3% · −43% | +32% · +3% | +4% · −42% | −17% · −55% |
| 4 | Haiku | 3 | 12/12 | −10% · +21% | −5% · +32% | −7% · +26% | −40% · −21% |
| 5 | Haiku | 3 | 12/12 | +13% · +5% | +27% · +6% | +21% · +8% | −22% · −42% |

### A real project

The batch simulation of a private game engine (C++20, Windows, about 7,000 lines), checked against references that do not use wz:

- Wall time 1.67 s ± 15 ms, against 1.75–1.79 s from bash timing, which includes process start.
- The stdout SHA-256 matches `sha256sum`.
- 1 and 80 simulated fights both take about 1.7 s: startup dominates.
- A small A/B on making it 1.5× faster with identical output (Haiku, 50-turn cap, one stalled run excluded) had no passing run in either arm. One wz run reached 3.49× but changed the output, and the judge rejected it. Inconclusive.

## Measurement accuracy

Programs with a known answer, checked in CI on every commit. The hosted runners have no GPU: there the GPU rows check only that the GPU numbers are marked unknown, and they were run on a machine with a GPU ([GPU programs](#gpu-programs) below).

| Linux (`ctest -L validation`) | Expected | Recorded |
|---|---|---|
| write + fsync 64 MiB | 67,108,864 B, 64 writes | 67,108,864 B, 64 writes |
| 100 CUDA launches, 2 × 256 MiB copies | 100 launches, 536,870,976 B | 100 launches, 536,870,976 B |
| 100,000 malloc/free | ≥ 100,000 | 100,014 (includes startup) |
| two functions, 75/25 of the CPU | 0.75 / 0.25 | 0.742–0.757 / 0.241–0.258 |
| touch 256 MiB | ≥ 256 MiB peak | 259 MiB |
| `true` while the measuring process holds 64 MiB | about 1 MiB | under 16 MiB (`wz_tests`) |

Before the fix in the development build, a fork carried wz's own memory into the program's peak on Linux: with NVML loaded, `true` peaked at 21.7 MiB and `python3 -c pass` at 21.5 MiB (GNU time: 1.1 and 9.9 MiB; now 1.12 and 10 MiB). Programs above about 22 MiB were not affected. CI has no GPU, so its checks did not see it.

| Windows (`native_fidelity`) | Expected | Recorded |
|---|---|---|
| write 64 MiB | 67,108,864 B, 64 writes | 67,108,864 B, 64 writes |
| two functions, 75/25 of the CPU | 0.75 / 0.25 | 0.747 / 0.253 (mean of 30 runs of 1.5 s; one run varies by ±0.03) |
| touch 256 MiB | ≥ 256 MiB peak | 260 MiB |
| 4 child processes, 0.4 s each | 1.6 s CPU | 1.73 s (includes `cmd.exe`) |
| sleep 300 ms | no CPU time | 3 ms |
| 256 MiB of D3D11 buffers | ≥ 256 MiB of GPU memory, engine time | 265 MiB, 0.11 s |
| a program without GPU | 0 | 0 B, 0 s |

At the released 100 Hz, half a second of CPU gives about 50 samples, and a function's share can be off by more than 10 points.

**Is a change real?** v0.3.0 on a Windows desktop in use: a Python program and two C++ programs (called 17 ms and 85 ms in the scripts; about 25 and 74 ms with process start in the later comparison below), each as it is and with a load. Two comparisons with a plan fixed before; 360 pairs of unchanged runs and 120 changed ones per column. Not from the same time, so compare columns only inside the second.

| | First comparison: `--repeat 3` | Second: `--repeat 3` | Second: `--repeat 5` |
|---|---|---|---|
| Nothing changed, but better or worse reported | 18 of 360 (5.0%) | 30 of 360 (8.3%) | 9 of 360 (2.5%) |
| 10% more work, found | 41 of 120 | 14 of 120 | 11 of 120 |
| 20% more work, found | 72 of 120 | 48 of 120 | 48 of 120 |

- "20% more work" made wall time 12–18% longer, because start-up is fixed ("10%": 7–9%). A verdict on a difference that small is often not found, and sometimes found where nothing changed.
- Seven of the nine false verdicts of `--repeat 5` are in metrics other than time.
- Single runs, v0.2.0: 38 of 48 (Python, 0.1 s) and 4 of 20 (C++, 0.9 s) unchanged comparisons were called a change. An earlier claim here, 0 of 24 with `--repeat 3`, came from a quiet machine and did not hold.

## GPU programs

CI has no GPU, so these were measured on one: RTX 3060 Ti, driver 610.88, WSL2, CUDA 13.3, Nsight Systems 2026.1.3, the development build (2026-12-08). Script and summary: [validation/gpu](validation/gpu/run.sh).

| Kernels and copies, 5 runs each | Expected | wz `--deep=cuda`, median | nsys, median | Difference |
|---|---|---|---|---|
| 2,000 kernels of 10 µs | 2,000 kernels | 21.805 ms | 21.805 ms | +0.001% |
| 1,000 kernels of 100 µs | 1,000 | 100.887 ms | 100.971 ms | −0.08% |
| 200 kernels of 1 ms | 200 | 200.225 ms | 200.221 ms | +0.002% |
| 50 kernels of 10 ms | 50 | 500.020 ms | 500.016 ms | +0.001% |
| 100,000 tiny kernels | 100,000 | 87.336 ms | 87.308 ms | +0.03% |
| 64 MiB pinned, 20 each way | 1,342,177,280 B each way | 101.942 ms | 102.290 ms | −0.34% |
| 1 MiB pageable, 200 each way | 209,715,200 B each way | 16.459 ms | 16.471 ms | −0.08% |
| 64 MiB pageable, 20 each way | 1,342,177,280 B each way | 278.9 ms | 297.8 ms | −6.3% |

Counts and bytes were exact in every run. Large pageable copies vary from run to run (wz 251–325 ms, nsys 280–303 ms), which covers the 6%.

**Kernels without asking.** `wz run --repeat 3` on a GPU program gave the `kernels` line in 5 of 5 runs, from the run for hot functions, which is not timed. With 100,000 tiny kernels, CUPTI took 30% of the CPU samples of that run; wz now leaves its own probes out of hot functions.

**Another program on the GPU** (200 kernels of 1 ms, while another process fills every SM). WSL's NVML does not list every program: polled every 100 ms beside a running program, it listed both, one of the two, or neither. With the other program running, wz named it in 1 of 5 runs and said unknown in 4; alone, unknown in 5 of 5; it never named a program that was not there. (The build before reported none seen as 0, and named it in 3 of 5.) Native Linux was not measured; on Windows it is not supported, because NVML lists every desktop program there.

| Overhead: the program's own time, main to exit; median of 10 sets of 3 (lowest to highest set) | Without wz | `wz run --repeat 3` | `--deep=cuda` |
|---|---|---|---|
| 64 MiB pinned, 10 each way | 304.9 ms | +2.5% (−1.0 to +5.7) | +10.4% (+4.3 to +13.7) |
| 200 kernels of 1 ms | 398.1 ms | −5.3% (−7.0 to +0.9) | +2.7% (−0.7 to +11.3) |
| 20,000 tiny kernels | 538.4 ms | −21.9% (−45.4 to +3.2) | +7.6% (−33.6 to +64.2) |

Why the kernels finish sooner under wz is not known: NVML held open by another process (365.9 against 366.0 ms without) or polled every 100 ms as wz does (+0.6%) does not do it. The 20,000 tiny kernels take 300 to 540 ms from run to run without wz, so that row shows nothing. CUPTI costs 3–10%; with `--repeat` it runs only in the untimed run.

## Against other measurement tools

No AI takes part. Every tool measures the same program twice, A and then B, and says whether B is slower. B does the same work as A, or 10% or 20% more. The plan was fixed before the first run: 210 pairs, tools in random order, 3.0 hours, no errors, no run dropped. Windows desktop in use; two C++ programs (25 and 74 ms) and a Python program (113 ms).

hyperfine 2.0.0 with its own `welch_ttest.py` (p < 0.05), pyperf 2.11.0 with `compare_to`, asv 0.6.6 with `asv compare`. **wz dev is not released:** `--repeat auto` (10 repetitions) with asv's rule, copied, so being as careful as asv is by design.

| | Nothing changed, change reported | 20% more work: slower, as planned | 20% more work: slower, wall time only | 10% more work: slower, wall time only | Seconds per comparison |
|---|---|---|---|---|---|
| wz dev, `--repeat auto` | 1 of 120 (0.8%) | 51 of 60 | 32 of 60 | 0 of 30 | 2.0 |
| wz v0.3.0, `--repeat 5` | 8 of 120 (6.7%) | 39 of 60 | 20 of 60 | 8 of 30 | 1.1 |
| wz v0.3.0, `--repeat 3` | 11 of 120 (9.2%) | 45 of 60 | 27 of 60 | 7 of 30 | 0.7 |
| hyperfine, default | 30 of 120 (25%) | 45 of 60 | 45 of 60 | 22 of 30 | 6.7 |
| hyperfine, 10 runs | 12 of 120 (10%) | 40 of 60 | 40 of 60 | 14 of 30 | 2.6 |
| pyperf, default | 7 of 45 (16%) | 23 of 24 | 23 of 24 | not measured | 58 |
| pyperf, 10 values | 13 of 120 (11%) | 37 of 60 | 37 of 60 | 17 of 30 | 10.7 |
| asv, default | 0 of 120 (0%) | 16 of 60 | 16 of 60 | 0 of 30 | 6.3 |
| one plain timing | 33 of 120 (28%) | 51 of 60 | 51 of 60 | 14 of 30 | 0.2 |
| mean of three plain timings | 37 of 120 (31%) | 52 of 60 | 52 of 60 | 21 of 30 | 0.5 |

The plan compares wz dev with three defaults on two outcomes (Fisher, Holm over 6). False reports: fewer than hyperfine (p < 0.0001) and pyperf (p = 0.002), no difference from asv (p = 1). 20% more work, as planned: no difference from hyperfine or pyperf (p = 0.76 each), more than asv (p < 0.0001).

**The planned outcome favours wz, so read the wall-time column.** The plan counts any change wz reports. On the Python program the extra work took 14% more peak memory (a separate launcher agrees) and wz found 20 of those 20 pairs, 1 of them by wall time; the other tools gave no memory here. On wall time only, decided after the run and not corrected, wz dev finds 32 of 60: fewer than hyperfine (p = 0.02) and pyperf (p = 0.0001) by default, not different from their 10-run settings (p = 0.19, 0.46), more than asv (p = 0.005; asv runs a command inside Python, which dilutes short programs).

Where wz is worse:

- **Small slowdowns.** A change must be about 10%, so none of the +10% pairs was found by time. The extra work made wall time 14.5%, 16% and 6% longer (25 ms, 74 ms, Python) on the +20% pairs: the Python one is below the limit by design. Tools that find more also report changes that are not there in 10–25% of unchanged pairs, plain timing in about 30%.
- **Python hot functions.** Two functions at 75/25 of the CPU: py-spy 72/28. wz sees only the interpreter. (Native code: wz 73/27.)
- **Length.** One workflow prints 1,557–1,648 characters in wz dev, 1,490–1,578 in hyperfine, 1,554 in asv, 862–892 in pyperf (10 values). hyperfine's and asv's contain long scratch paths; wz shortens them. wz's text also has CPU, memory, hot functions and whether the output is the same.

Not settled: the reported wall time of A, against a separate launcher, is 0.82–0.96 of it in wz, 0.87–0.98 in hyperfine, 0.97–1.12 in pyperf and 0.89–0.99 in asv. The clocks include different parts of process start, so this does not say which is right.

Limits: plan, harness and programs are by wz's side; wz dev is a MinGW build, the released one MSVC; one machine, three programs, Windows (Linux below); pyperf's default only 69 pairs, because it takes a minute; hyperfine prints no verdict, so its script decides; pyperf's "hidden because not significant" counts as no change. Not run: perf, samply, benchstat, Google Benchmark (Linux only, administrator rights, Go only, or a C++ library). Plan, harness and raw data: [validation/market](validation/market/README.md).

**Linux (2026-12-08).** The same comparison under WSL2 (Ubuntu 24.04) on the same machine, with its own plan fixed before the first run ([PLAN-linux.md](validation/market/PLAN-linux.md); its hash and the harness's are in the first line of the raw data): same programs, pairs, seed and tool versions, without the v0.3.0 arms. 210 pairs, 1.7 hours, no errors, no run dropped. The programs take 17 ms, 69 ms and 60 ms (Python 3.12). wz dev is v0.4.0 with the changes since (not released).

| | Nothing changed, change reported | 20% more work: slower, as planned | 20% more work: slower, wall time only | 10% more work: slower, wall time only | Seconds per comparison |
|---|---|---|---|---|---|
| wz dev, `--repeat auto` | 0 of 120 (0%) | 54 of 60 | 53 of 60 | 6 of 30 | 1.7 |
| hyperfine, default | 32 of 120 (27%) | 60 of 60 | 60 of 60 | 29 of 30 | 6.6 |
| hyperfine, 10 runs | 15 of 120 (13%) | 60 of 60 | 60 of 60 | 27 of 30 | 1.8 |
| pyperf, default | 12 of 45 (27%) | 24 of 24 | 24 of 24 | not measured | 31 |
| pyperf, 10 values | 10 of 120 (8%) | 60 of 60 | 60 of 60 | 28 of 30 | 3.4 |
| asv, default | 0 of 120 (0%) | 38 of 60 | 38 of 60 | 2 of 30 | 4.7 |
| one plain timing | 17 of 120 (14%) | 58 of 60 | 58 of 60 | 22 of 30 | 0.1 |
| mean of three plain timings | 13 of 120 (11%) | 60 of 60 | 60 of 60 | 27 of 30 | 0.4 |

Planned tests (Fisher, Holm over 6): false reports fewer than hyperfine and pyperf (p < 0.001 each), no difference from asv (p = 1); 20% more work found more often than asv (p = 0.004), not different from hyperfine (p = 0.08) or pyperf (p = 0.35). Wall time only (planned here, not corrected): wz finds fewer than hyperfine by default and with 10 runs, and pyperf with 10 values (p = 0.013 each), no difference from pyperf's default (p = 0.18), more than asv (p = 0.003). As on Windows, wz trades small slowdowns for fewer false reports: the 10% pairs were 7–10% slower, below its limit. Raw data: `validation/market/raw-linux.jsonl`.

## Overhead

Wall time of the program under wz, median, against the same program without.

| | Default collectors |
|---|---|
| Windows, native loop, 1 s, little memory, as the timed runs of `--repeat` (all but sampling) | +0.11% and +0.16% |
| Windows, the same, a single run (sampled while timed) | +1.06% to +1.26% |
| Windows, Python loop, 0.76 s, as the timed runs of `--repeat` | +1.99% and +0.18% |
| Windows, the same, a single run | +2.17% to +3.19% |
| Windows, `matmul`, 4 s, memory-bound | **+15%** |
| Windows, `matmul` with its loops swapped, 0.3–0.6 s | **−29%**, not stable (see below) |
| Windows, `hotspot`, 1 s | −1% |
| Linux, 4 threads of computation | +1.4% |
| Linux, 512 MiB of memory | +3.2% |
| Linux, GPU | −0.7% (noise) |
| Linux (WSL2), native loop, 1 s, a single run; as the timed runs of `--repeat` | +0.59% (+0.43 to +0.74); −0.00% |
| Linux (WSL2), Python loop, 0.61 s, a single run; as the timed runs of `--repeat` | +1.69% (+0.37 to +2.76); +0.93% (−0.39 to +2.85) |

An earlier version of this table had only one Windows row, "+0.8%", which was measured against wz with time and memory only, not against the program without wz; the README read it as "under 1%". It also said nothing about memory-bound programs.

**The four rows of loops** (2026-12-02): the v0.4.0 candidate and then the build with the fix for processes outside the job (two numbers, or the range over two sets), two sets of 60 blocks, each block with every arm once in random order; the program times its own work, so process start is not in it; median over blocks of the ratio to the same block without wz. The second set measured the timed runs of `--repeat` as they are (`--only` all collectors but `profile`); the first had only `--only cpu,memory`: +0.05% and +0.11% native, +0.09% and +1.80% Python. 95% intervals (bootstrap over blocks): native +0.84% to +1.47% for a sampled run, −0.12% to +0.31% for the others; Python −1.87% to +6.21%, noisier. The fix changes nothing measurable: −0.05% and +0.03% native, −0.86% and +0.32% Python, every interval within −2.83% and +2.04%. Script, program and every value: [validation/overhead](validation/overhead/windows.py) (the second set with `--only cpu,memory,gpu,io,network,energy,os,instruction` in place of `--only cpu,memory`). A third set (2026-12-03, `windows-2026-12-03-py313.csv`) ran the same loops under Python 3.13 and compared the build with the fix against the build that also reads Python functions while sampling: a sampled run +0.51% and +1.19% against no wz, the difference between the builds +1.47% [−1.41%, +3.43%] on Python and +0.06% [−0.08%, +0.18%] native, so reading the Python function adds no time that could be measured here. One machine; a Python whose interpreter wz cannot sample is not covered.

**The three `matmul` and `hotspot` rows** are the released v0.3.0, 12 runs each in random order, against a plain timer (process creation to exit), taken after round 10 to find the cause of its wrong speedups:

| Median wall time (lowest to highest) | `matmul` | `matmul`, loops swapped | `hotspot` |
|---|---|---|---|
| Plain timer | 4.07 s (3.70–5.18) | 0.51 s (0.33–0.61) | 0.97 s (0.92–1.02) |
| wz, time and memory only | 4.00 s (3.71–4.10) | 0.51 s (0.31–0.59) | 0.99 s (0.92–1.04) |
| wz, all but hot functions | 4.09 s (3.88–4.41) | 0.44 s (0.31–0.58) | 0.99 s (0.95–1.04) |
| wz, time, memory and hot functions | 4.78 s (4.67–4.87) | 0.36 s (0.32–0.45) | 0.94 s (0.91–1.06) |
| wz, default | 4.68 s (4.52–4.88) | 0.37 s (0.33–0.40) | 0.96 s (0.93–1.02) |

Hot-function sampling (100 Hz, on by default) is what changes the time: it slows the slow program and speeds up the fast one, so a speedup from one to the other is overstated. Why the fast program gets faster is not known. Without sampling its time falls in two groups, about 0.3 s and about 0.5 s and more, and it differs which of them is the median: in a second set of 8 runs (a development build) the plain timer gave 0.33 s, and wz 0.37 s by default. Sampled, the time is 0.3 to 0.45 s in every set. The slow program was 6–15% slower in every set. One machine (Ryzen 7 5800X). On Linux (WSL2, the development build, 12 runs each), where the kernel samples, no setting moved a median by more than 4%: by default +1.9% (`matmul`), +1.0% (loops swapped), +1.1% (`hotspot`); with `--repeat 3` +1.1%, +1.0%, +1.1%. Until it is fixed, `wz run --only cpu,memory` does not sample. Reproduce: `python validation/sampler_effect.py WZ`.

Optional Linux probes cost more: the heap probe +59% on a loop that only calls malloc and free, CUDA tracing +14% on a launch-heavy loop.
