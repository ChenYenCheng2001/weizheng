# ADR 0003 — Native collectors, separately built probes

**Status:** accepted

## Context
Behavioral fidelity and low overhead require the lowest-level interface that is available without
extra privileges; missing hardware or permissions must not break the core.

## Decision
- Collectors use native interfaces directly: `wait4` rusage, procfs, `perf_event_open`, NVML (`dlopen`,
  no build dependency), powercap. They never touch the database; they return an `Output` to `collect`.
- Default is **shallow** (cheap: rusage, procfs sampling, PMU counters, NVML polling, and `profile`:
  1 kHz task-clock sampling + ELF symbolization). **Deep** collectors are opt-in per run because they
  run inside the target and cost measurably: `alloc` (heap probe, ≈4 ns per heap call) and `cuda`
  (CUPTI activity, +14% on a launch-heavy workload).
- *Amended after the first agent A/B run:* `profile` started as deep. Its overhead measured within noise,
  and an agent that collected without it fell back to hand-written timing code. It is now shallow, and
  samples without a symbol are kept per mapped file (`[libc.so.6] (no symbol)`) instead of disappearing
  (metric definitions bumped to v2).
- Probes run inside the target and are built independently (`src/probes/CMakeLists.txt`, usable standalone):
  - `libwz_alloc.so` via `LD_PRELOAD`, forwarding to glibc `__libc_*`, no libstdc++ runtime dependency.
  - `libwz_cuda.so` via `CUDA_INJECTION64_PATH` (the driver's official injection hook), only built when
    CUPTI headers/library are found.
  - Probe → collector IPC is a per-process text file in a per-run temp dir (not final; see BACKLOG).
- Timestamps: every event is relative to the run's `CLOCK_MONOTONIC` t0. REALTIME offset and CUPTI clock
  offset are calibrated with the tightest of several bracketed reads; the error bound is stored.
- PMU counters are user-space only (`exclude_kernel`) on every host so values are comparable across
  machines regardless of `perf_event_paranoid`.

## Consequences
- Any capability that is absent (no GPU, PMU not exposed in a VM, RAPL root-only, static binary for
  `alloc`) becomes a reasoned unknown; the rest of the run is unaffected.
- eBPF is deferred (needs CAP_BPF; see BACKLOG).
