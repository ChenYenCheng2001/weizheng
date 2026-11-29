# Benchmarks

One host: Windows 11, 16 logical CPUs, RTX 3060 Ti; Linux numbers are from WSL2 (Ubuntu 24.04, GCC 13) on the same machine. Every run of a round is included.

## Agents with and without wz

**Tasks.** `matmul`: at least 3× faster, peak memory within +10%. `hotspot`: at least 5× faster, identical output. Claude Code runs headless; arms are interleaved. An independent script rebuilds the result, checks the output, and measures speedup and memory.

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

Programs with a known answer, checked in CI.

| Linux (`ctest -L validation`) | Expected | Recorded |
|---|---|---|
| write + fsync 64 MiB | 67,108,864 B, 64 writes | 67,108,864 B, 64 writes |
| 100 CUDA launches, 2 × 256 MiB copies | 100 launches, 536,870,976 B | 100 launches, 536,870,976 B |
| 100,000 malloc/free | ≥ 100,000 | 100,014 (includes startup) |
| two functions, 75/25 of the CPU | 0.75 / 0.25 | 0.742–0.757 / 0.241–0.258 |
| touch 256 MiB | ≥ 256 MiB peak | 259 MiB |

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

**Is a change real?** How often an unchanged program was reported as better or worse, on a busy desktop (wall time varied by 3–13% between runs):

| | single runs | `--repeat 3` | `--repeat 5` |
|---|---|---|---|
| Python, 0.1 s | 38 of 48 | 12 of 48 | 2 of 24 |
| C++, 0.9 s | 4 of 20 | 0 of 20 | 0 of 24 |

The first two columns were measured in alternation with v0.2.0 (38, 18 and 4, 4), which forgot the tick error of CPU times when repeating; `--repeat 5` was measured at another time. An earlier claim here, 0 of 24 with `--repeat 3`, came from a quiet machine and did not hold. Three repetitions are a compromise: enough for the large changes agents look for, not for a change under 30% of a short, noisy program, which 3 repetitions found in 10 of 40 comparisons.

## Overhead

Wall time of the program under wz, median, against the same program without.

| | Default collectors |
|---|---|
| Windows, one thread of computation | +0.8% (against wz with time and memory only) |
| Linux, 4 threads of computation | +1.4% |
| Linux, 512 MiB of memory | +3.2% |
| Linux, GPU | −0.7% (noise) |

Optional Linux probes cost more: the heap probe +59% on a loop that only calls malloc and free, CUDA tracing +14% on a launch-heavy loop.
