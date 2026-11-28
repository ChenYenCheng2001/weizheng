# Validation results

Host: WSL2 (Linux 6.6.87.2-microsoft-standard-WSL2), Ubuntu 24.04, 16 logical CPUs, 7.7 GiB,
NVIDIA RTX 3060 Ti (driver 610.88), GCC 13.3, wz 0.1.0, CUPTI 12.0 (PyPI wheels), 2026-11-28.
Reproduce: `ctest --preset ci -L validation -V`, `validation/overhead.sh`, `validation/context.sh`.

## Acceptance criteria (CLAUDE.md §9)

| Criterion | Status | Evidence |
|---|---|---|
| Fewer tokens and tool calls than agents using existing tools | **open**: A/B harness ready, not yet run | `validation/agent/run.sh` / `run_wsl.sh` (Claude Code headless, same model, with vs without the wz MCP server); wz side of one loop measured below |
| Shorter complete optimization loop | **open**: same A/B | same runs record wall time and turns |
| Same or better optimization results | **open**: same A/B | `validation/agent/check.sh` judges both arms with one measurement; validated: unmodified tasks fail (1.04×, 1.01×), reference fixes pass (matmul i-k-j 12.8× at RSS ×1.00, hotspot `+=` 21.7×) |
| Detects defined trade-offs and regressions | **met** | unit tests (trade-off, regression, improvement, noise); matmul naive→transposed reported as trade-off (faster, more page faults) |
| Correctness, traceability, low overhead | **met** | 8 ground-truth workloads below; `query --trace`; shallow overhead within noise |

## Agent A/B, round 2 (after the fixes; same setup as round 1)

Planned 20 runs; runs 9–20 aborted instantly (0 tokens, usage limit reached) and are excluded.
Valid: n = 2 per cell. Raw data: [agent/results-round2.csv](agent/results-round2.csv).

| task | arm | n | pass | speedup | tool calls (wz) | turns | context tokens | output tokens | cost $ | wall s |
|---|---|---|---|---|---|---|---|---|---|---|
| matmul | baseline | 2 | 2/2 | 38.7x | 11.0 (0.0) | 15.5 | 412624 | 4644 | 0.186 | 86 |
| matmul | wz | 2 | 2/2 | 36.9x | 11.5 (5.5) | 13.0 | 248920 | 3502 | 0.137 | 52 |
| hotspot | baseline | 2 | 2/2 | 23.0x | 11.0 (0.0) | 16.5 | 488974 | 5067 | 0.178 | 59 |
| hotspot | wz | 2 | 2/2 | 22.7x | 12.0 (4.5) | 13.0 | 264718 | 3033 | 0.134 | 30 |

| task | tool calls | turns | context tokens | output tokens | cost | wall time |
|---|---|---|---|---|---|---|
| matmul | +5% | −16% | −40% | −25% | −26% | −39% |
| hotspot | +9% | −21% | −46% | −40% | −24% | −50% |

**Reading:** after the fixes, wz reduced context tokens (−40 to −46%), output tokens, cost, turns and wall
time on both tasks at equal solution quality (all pass, same speedups). Tool calls were **not** reduced
(+5 to +9%; each wz run pays one `ToolSearch` to load the MCP schemas). n = 2 per cell is indicative,
not statistically conclusive; rerun round 2 at n ≥ 5 to confirm.

## Agent A/B, round 1 (2026-11-28, before the fixes below)

Claude Code 2.1.332 headless, model `sonnet`, Windows host with builds in WSL (`validation/agent/run_wsl.sh`),
both arms identical except the wz MCP server; arms interleaved; judged by `check.sh`. n = 2 per cell.
Raw data: [agent/results-round1.csv](agent/results-round1.csv).

| task | arm | n | pass | speedup | tool calls (wz) | turns | context tokens | output tokens | cost $ | wall s |
|---|---|---|---|---|---|---|---|---|---|---|
| matmul | baseline | 2 | 2/2 | 37.6x | 10.0 (0.0) | 14.0 | 364118 | 4470 | 0.152 | 78 |
| matmul | wz | 2 | 2/2 | 24.7x | 12.0 (3.5) | 13.5 | 248550 | 3452 | 0.137 | 48 |
| hotspot | baseline | 2 | 2/2 | 22.4x | 13.0 (0.0) | 17.5 | 486468 | 4662 | 0.176 | 53 |
| hotspot | wz | 2 | 2/2 | 21.8x | 19.0 (5.5) | 20.5 | 479704 | 5538 | 0.201 | 52 |

| task | tool calls | turns | context tokens | output tokens | cost | wall time |
|---|---|---|---|---|---|---|
| matmul | +20% | −4% | −32% | −23% | −10% | −38% |
| hotspot | +46% | +17% | −1% | +19% | +14% | −3% |

**Reading:** both arms solved every task, so the tasks did not separate the arms on outcome. On matmul,
wz cut context, output and wall time but not tool calls. On hotspot, wz was worse. With n = 2 none of
this is statistically meaningful. Two wz defects were visible in the transcripts and are fixed:

1. The agent queried hot functions on a run collected without profiling, got an **empty list with no
   reason** (an Explicit-Unknowns violation), and fell back to ~8 hand-written timing calls.
   → Empty node listings now state why (`no function nodes: not_collected: ...`).
2. Profiling was opt-in, although its overhead measured within noise, and hotspot's time sat in libc
   internals without `.symtab` symbols, so it vanished into an anonymous "unresolved" bucket.
   → `profile` is on by default, the summary gets a `hot` line (top 3 functions), and unresolved samples
   are kept per file (`[libc.so.6] (no symbol)`). Registry entries bumped to v2.

Each wz run also pays one harness `ToolSearch` call to load the deferred MCP tool schemas.

## Behavioral fidelity (ground truth)

| Case | Workload | Expected | Recorded |
|---|---|---|---|
| cpu | 2 busy threads, 0.8 s | cores ≈ 2, cpu ≈ 1.6 s | cores.mean 2.01–2.11, time.cpu 1.61–1.74 s, wall 0.80–0.83 s |
| mem | touch 256 MiB, hold | peak ≥ 256 MiB | rss.peak 259.1 MiB, rss.sampled_max 259.1 MiB |
| io | write+fsync 64 MiB | 64 MiB, 64 syscalls | io.write.bytes 67 108 864 (exact), write.syscalls 64 |
| spawn | 4 children × 0.4 s CPU | cpu ≈ 1.6 s, children seen | time.cpu 1.62–1.75 s, processes.observed 5 |
| hot (deep profile) | hot_a 75% / hot_b 25% | ratios | 1001–1004 samples, hot_a 0.742–0.750, hot_b 0.250–0.258, unresolved 0 |
| alloc (deep alloc) | 100 000 malloc/free, 10 leaks | ≥ 100 000, leak ≥ 640 B | count 100 014, frees 100 003, leaked 74 456 B (incl. libstdc++ pools) |
| gpu (shallow) | 2 × 256 MiB device buffers | +512 MiB | gpu.memory.used.delta_max 655 MiB, util.sampled_max 60–83% |
| gpu (deep cuda) | 100 saxpy launches, 2 × 256 MiB HtoD + 64 B DtoH | 100, 536 870 976 B | cuda.kernel.count 100, memcpy.bytes 536 870 976 (exact), kernel node `saxpy` ×100 |
| blind spots | process shorter than one interval | sampled = unknown, exact present | `cpu.cores.sampled_max` / `memory.rss.sampled_max` unknown with reason; rss.peak present; no silent unknowns in DB; summary lists `?` lines |

Without a GPU (CI), `validation.gpu` checks that `gpu.*` is an explicit unknown and skips.

## Observation overhead (median of 5)

| workload | collectors | bare (s) | under wz (s) | overhead |
|---|---|---|---|---|
| cpu 4 threads | shallow | 1.503 | 1.524 | +1.4% |
| matmul blocked 768 | shallow | 0.211 | 0.196 | −7.1% |
| matmul blocked 768 | --deep=profile | 0.196 | 0.194 | −0.7% |
| alloc 3M × 64 B | shallow | 0.022 | 0.021 | −5.2% |
| alloc 3M × 64 B | --deep=alloc | 0.022 | 0.035 | +59.3% |
| mem 512 MiB | shallow | 0.507 | 0.523 | +3.2% |
| gpu saxpy 256 MiB × 200 | shallow | 0.813 | 0.808 | −0.7% |
| gpu saxpy 256 MiB × 200 | --deep=cuda | 0.815 | 0.929 | +13.9% |

Shallow collection and task-clock profiling are within run-to-run noise (negative values are noise:
"bare" includes bash fork/exec, `time.wall` is exec→exit). Deep `alloc` adds ≈ 4 ns per heap call
(worst case: a loop doing nothing but malloc/free); deep `cuda` adds CUPTI activity tracing cost.
Both are opt-in for the branch being investigated.

## Context cost of one loop through wz

`validation/context.sh`: matmul naive → transposed, then one deep drill-down.

| step | call | bytes | tokens |
|---|---|---|---|
| baseline | wz collect | 1276 | ~319 |
| candidate | wz collect | 888 | ~222 |
| compare | wz diff | 874 | ~218 |
| deeper on the hot branch | wz collect --deep=profile | 964 | ~241 |
| hot functions | wz query --node function | 50 | ~12 |
| **total** | 5 calls | 4052 | ~1013 |

The diff from that loop: the faster variant is flagged as a **trade-off**, not a plain win:

```
diff 1[naive] -> 2[transposed]  `wz-bench matmul n=512 variant=naive` -> `wz-bench matmul n=512 variant=transposed`
worse   memory.page_faults 928 -> 1187 (+27.9%)
worse   memory.page_faults.minor 928 -> 1187 (+27.9%)
better  instruction.ipc 1.17 -> 2.42 (+107%)
better  instruction.cache.misses 61.5M -> 411k (-99.3%)
better  instruction.cache.miss_ratio 0.176 -> 0.0225 (-87.2%)
better  gpu0: energy.gpu 10.3 J -> 3.85 J (-62.8%)
better  instruction.cycles 810M -> 393M (-51.5%)
better  time.wall 165 ms -> 80.6 ms (-51.3%)
better  time.cpu 181 ms -> 88 ms (-51.3%)
better  time.cpu.user 181 ms -> 88 ms (-51.3%)
verdict: trade-off (8 better, 2 worse; 24 unchanged within ±5% or noise)
? gpu.memory.used.delta_max ok -> unknown: needs baseline and samples
? gpu(8) memory(3) os(1) ok -> unknown: no sample: target ended within the first interval
context: command differs
```

## Sanitizers

ASan + UBSan build (GCC 13): 11/11 tests pass (`ctest --preset asan`; NVIDIA driver one-time allocations
suppressed in `tests/lsan.supp`, CUDA needs `ASAN_OPTIONS=protect_shadow_gap=0`).
