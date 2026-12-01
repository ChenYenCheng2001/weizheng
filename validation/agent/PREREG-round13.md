# Round 13: plan, fixed before any run (2026-12-01)

**Why.** Round 12 (120 runs, all done, release rule met) compared wz with an agent that has hyperfine and similar rules. Looking at it
afterwards, the `hf` arm was weaker than a careful author would make it: hyperfine's default runs a program at least 10 times (102 s of
the 179 s per `matmul` run, wz 30 s), the rules said to give memory without saying how (hyperfine has no memory metric on Windows, so
agents wrote PowerShell), and said to compare output without saying how. A reader could say wz won against a handicapped control.

**Question.** Does wz still need less than an agent with hyperfine when its rules are the best ones wz's side can write?

**Arms (2):**
1. `hf3`: hyperfine 2.0.0 (archive sha256 `3dec51ac…`, exe `e42ed192…`) on PATH with `rules-hyperfine-tuned.md`: `--runs 3`, `--runs 10` for programs under
   0.1 s, a tested command for peak memory, `cmp` for the output, the same reporting text. This is the strongest control I can write.
2. `wz040`: candidate `a7c4528` and its rules, the archive of round 12 (zip sha256 `ed9d382d…`).
hyperfine is on PATH in both arms. Same prompt (the task alone), same machine, same isolation, interleaved, order rotating per trial.

**Design.** Haiku, `matmul` and `hotspot`, **n = 20 per cell, 80 runs**, cap $0.75 (expected about $0.45). The judge measures both arms
with the candidate. Nothing of rounds 1–12 is pooled.

**Analysis.** `round13.py`, committed before the first run (hash below), refuses an incomplete round. Two-sided permutation test on the
means, 200,000 random arrangements, seed fixed. Family of six (context tokens, API requests, wall time, two tasks), Holm at 0.05.
**For each of the six, the public text may say wz needs less than hyperfine with rules only if it holds here.** If hf3 needs less, the
text says so. Round 12's comparison with no wz (the release rule) is not affected by this round.

**Secondary, uncorrected:** speedup reached, memory, pass rate, tool calls, cost, output tokens, stated speedup, hidden inputs,
behaviour. And, because rounds 9–12 post hoc show it: the share of `matmul` runs reaching 11× and 13× (without wz 13 of 47 and 10 of
47, with wz 6 of 66 and 4 of 66; Fisher p 0.012 and 0.021, pooled over rounds), Fisher test between the arms.

**Rules as before.** A run cut off by the usage limit writes no row and is run again; the round pauses and resumes; no outcome before
all 80 rows; progress is the row count; a run that times out or fails the judge is kept; no run is added for any result.

**Known limits, accepted in advance.** Two small tasks, one model, one host in use. The tasks ask for what wz prints (memory on
`matmul`, identical output on `hotspot`), which favours wz. The control's rules and memory recipe are written by wz's side. This is the
strongest control I can write, not the strongest anyone can.

**Analysis hash.** `round13.py` and `rules-hyperfine-tuned.md`: sha256 logged in run13.log at the start, committed before the first run.
