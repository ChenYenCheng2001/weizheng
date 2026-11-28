# weizheng (`wz`)

**A mirror for coding agents.** A lightweight, native, traceable performance observer that lets an
agent keep optimizing a program with the fewest tool calls and the least context.

```
CLI / MCP
    ├── collect → Native Collectors → SQLite
    ├── query   → SQLite
    └── diff    → SQLite
```

Three operations, no analysis engine: wz observes and keeps the facts; the agent reasons.

## Install

Linux x86_64/arm64 (Windows: use WSL2).

```bash
curl -fsSL https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.sh | bash   # -> ~/.local/bin/wz
```

From source (CMake ≥ 3.24, Ninja, GCC ≥ 11 or Clang ≥ 15; everything else is vendored):

```bash
cmake --preset ci && cmake --build --preset ci && ctest --preset ci
cmake --install build/ci --prefix ~/.local
```

The CUDA probe is built when CUPTI is found (CUDA toolkit, or `-DWZ_CUPTI_ROOT=... -DWZ_CUDA_ROOT=...`).

## Use

```bash
wz collect --label naive -- ./mm 1024        # observe; prints the summary directly
wz collect --label blocked -- ./mm 1024
wz diff naive blocked                         # better/worse per metric, verdict, unknowns
wz collect --deep=alloc -- ./mm 1024          # go deeper only where it matters (heap; cuda for GPU)
wz query last --node function --top 5
wz query last --trace memory.rss.peak         # definition, source, fidelity, error, time base
wz query --sql "SELECT metric_id, value FROM metrics WHERE run_id = 3 AND status = 'ok'"
```

A summary is one line per resource plus a `hot` line (top functions); the most severe resource is expanded; unknowns are explicit
(real output, WSL2 + RTX 3060 Ti, `wz collect --deep=cuda -- wz-bench gpu mb=256 iters=100`):

```
run 1 ok exit=0 1.51 s [gpu] `wz-bench gpu mb=256 iters=100 hold_ms=600`
time         wall 1.51 s · cpu 674 ms
cpu 6%       cores.mean 0.445 cores (2.78% of 16 cores)
memory 5%    rss.peak 401 MiB (5.07% of 7.72 GiB) · page_faults 97.6k
gpu 25%      gpu0: memory.used.sampled_max 1.97 GiB (24.6% of 8 GiB) · util.sampled_mean 17.9% · power.sampled_mean 43.8 W (21.9% of 200 W)
cuda 13%     kernel.time 191 ms (12.6% of 1.51 s) · memcpy.time 54 ms (3.57% of 1.51 s) · gpu.active.ratio 0.162
io           read.bytes 20.5 MiB · write.bytes 12 KiB
network      rx.bytes 0 B · tx.bytes 0 B
energy       gpu0: gpu 91.8 J
os           processes.observed 1 · threads.sampled_max 5 · context_switches.voluntary 901 · context_switches.involuntary 4
instruction  count 2.01G · cycles 1.45G · ipc 1.39
> gpu expanded (most severe: 25% memory.used.sampled_max): gpu0: memory.used.baseline 1.33 GiB · memory.used.delta_max 655 MiB (7.99% of 8 GiB) · util.sampled_max 83% · mem_util.sampled_mean 20% · temp.sampled_max 46 C · clock.sm.sampled_mean 1170 MHz · throttle.ratio 0.2
? energy.cpu.package unsupported: no RAPL powercap interface
? gpu.memory.process.sampled_max unsupported: per-process GPU memory: Not Supported
off: alloc,profile (deeper: --deep=alloc,profile)
```

### MCP

```json
{ "mcpServers": { "wz": { "command": "wz", "args": ["mcp"] } } }
```

Tools `collect`, `query`, `diff` call the same core as the CLI under a hard budget (timeouts, output
size, rows); targets started over MCP cannot gain privileges (`PR_SET_NO_NEW_PRIVS`).

## What is observed

| Group | Source | Examples |
|---|---|---|
| time, cpu, os | `wait4` rusage, procfs | wall, user/system CPU, cores used, context switches, processes/threads |
| memory | rusage, procfs, heap probe (deep `alloc`) | peak RSS, sampled RSS/swap, page faults, allocations, leaks, size buckets |
| gpu | NVML (`dlopen`) | device memory (baseline/peak/delta), utilisation, power, clocks, throttling |
| cuda | CUPTI injection (deep `cuda`) | kernel time/count per kernel, memcpy bytes/time, GPU active ratio, timeline |
| io, network | procfs | storage bytes, syscalls; network is system-wide |
| energy | powercap RAPL, NVML | package and GPU joules |
| instruction | `perf_event_open` | instructions, cycles, IPC, branch/cache misses; hot functions (1 kHz sampling, ELF symbols) |

`wz query --defs` lists every metric with unit, fidelity, source, better-direction and limitations.
Missing hardware, drivers or permissions never break a run; they show up as `? ... unsupported/denied`.

## Docs

[docs/SPEC.md](docs/SPEC.md) · [docs/BACKLOG.md](docs/BACKLOG.md) · [docs/adr/](docs/adr) ·
[validation/RESULTS.md](validation/RESULTS.md) · [AGENTS.md](AGENTS.md) · [CLAUDE.md](CLAUDE.md) (architecture)

License: Apache-2.0
