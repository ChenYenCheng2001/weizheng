# Backlog

Deferred on purpose (CLAUDE.md §8: no visualization, no full agent-session observation, no
privileged helper yet). Each item names the concrete need that would justify it.

## Observation depth
- **eBPF probes** (`src/probes/bpf/`): off-CPU time with stacks, syscall latency, per-process network
  bytes, page-fault sites. Needs CAP_BPF/root → requires the deferred privilege helper.
- **PMU sampling on cycles** when the PMU is exposed (today: task-clock sampling), per-function IPC
  and cache misses.
- **perf MMAP/FORK/COMM records** instead of polling `/proc/<pid>/maps`, so samples from processes
  shorter than one interval resolve too (today they count into `instruction.profile.unresolved_ratio`).
- **Call stacks** (frame pointers / DWARF unwinding) for inclusive time.
- **CUPTI PC sampling / range profiling**: per-kernel stall reasons, achieved occupancy, SM efficiency.
- **PTX / SASS / assembly attribution** of hot kernels and functions.
- **Allocation call sites** in the heap probe (sampled backtraces), not only size buckets.
- **Per-process GPU memory under WSL/WDDM**, where NVML reports it as unavailable.
- **RAPL without root** via a minimal helper.

## Measurement quality
- Warm-up repetitions, CPU pinning and frequency/governor recording to reduce noise.
- Welch's t-test (or bootstrap) in `diff` when repetitions exist; today: relative threshold and 2σ.
- Calibrated self-overhead of each collector recorded per run.

## Infrastructure
- Probe IPC (per-process text files) is not final: unix socket or shared memory once streaming is needed.
- Event compaction for very long runs (today: uniform downsampling over `max_events`).
- `wz gc` / retention policy for large databases.
- macOS (no procfs/perf; would need different collectors), Windows native.
- Signed release artifacts and SBOM.

## Agent experiments (P4)
- Run `validation/agent/run.sh` at scale (≥ 5 trials per task and arm) and publish the CSV.
- Add GPU tasks (memcpy-bound, kernel-launch-bound) once GPU runners are available.
