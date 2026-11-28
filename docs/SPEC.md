# weizheng specification (v0.1)

Architecture and principles: [CLAUDE.md](../CLAUDE.md). Decisions: [adr/](adr). This file is the
behavioural contract of the CLI, MCP tools and the database.

## 1. Operations

| | CLI | MCP tool | Writes |
|---|---|---|---|
| collect | `wz collect [opts] -- CMD...` | `collect {command[], ...}` | one run |
| query | `wz query [RUN] [view opts]` | `query {...}` | — |
| diff | `wz diff A B [opts]` | `diff {a, b, ...}` | — |

CLI and MCP map their arguments onto the same `CollectArgs` / `QueryArgs` / `DiffArgs` and call the
same core functions (`src/ops.hpp`). Output is compact text by default, or JSON (`--json`, `format=json`).

### collect
Options: `--label L`, `--repeat N` (mean ± sample stddev per metric), `--timeout S` (per repetition),
`--interval MS` (sampling, default 100), `--cwd DIR`, `--deep[=alloc,cuda]`, `--only LIST`
(restrict shallow collectors: cpu, memory, gpu, io, network, energy, os, instruction).

Lifecycle per repetition: fork → child waits in its own process group → collectors `start`
(perf events attach with `enable_on_exec`) → t0 = CLOCK_MONOTONIC → exec → sampling ticks →
exit detected via pidfd (zombie kept with `WNOWAIT`) → final sample → `wait4` (rusage) → `finish`.
stdin is `/dev/null`; stdout/stderr are captured, tails stored (`query --output`).
Timeout / Ctrl-C: SIGTERM to the process group, SIGKILL after 2 s; the run is recorded with status
`timeout` / `interrupted`.

Run status: `ok`, `failed` (non-zero exit or signal), `timeout`, `interrupted`, `error` (could not
start; exit 127). CLI exit code: the target's (128+signal if killed), 124 timeout, 125 wz error.

The response is the summary view of the new run (no second call needed).

### query views
| Selector | View |
|---|---|
| (none) | recent runs (`--limit`) |
| `RUN` | **summary**: per group the depth-1 metrics; `hot`: top 3 functions by self samples; most severe group expanded (deeper metrics + top 5 detail nodes); `?` unknowns; deep collectors that were off |
| `--metric PREFIX` | every metric under the prefix, all nodes, with status/reason/samples/error |
| `--node KIND [--sort M] [--top N]` | ranked nodes (`function`, `kernel`, `memcpy`, `alloc_bucket`, `device`, `process`, `dso`); an empty listing states why (e.g. collector off) |
| `--trace METRIC` | definition (version, unit, source, scope, fidelity, direction, limitations), observations, relations, event counts, clock calibration, conditions, environment |
| `--events NAME` | time series downsampled to ≤ 24 points (bucket maxima keep spikes); spans: count and top names by total duration |
| `--output` | captured stdout/stderr tails |
| `--sql 'SELECT ...'` | one read-only statement; TSV text |
| `--defs [PREFIX]` | the compiled metric registry |

RUN selectors: `<id>`, `last`, `last~N`, `<label>` (latest with that label), `<label>~N`.

Severity (summary ranking only): value / capacity for metrics with `capacity_ref`; value / `time.wall`
for duration counters outside `time`. Group severity = max.

### diff
For each (node, metric) present in both runs on run/device nodes (or nodes of `--node KIND`):
significant iff |Δ/a| ≥ threshold (default 0.05), |Δ| > 2·√(σa²+σb²) (σ from `--repeat`), and the
larger value is above a floor (64 KiB for bytes, 1 ms for seconds). Classified by the metric's
direction: `better`, `worse`, `changed` (direction none / info). Verdict: `improvement`, `regression`,
`trade-off` (both), `no significant change`. Observation-state changes (ok → unsupported, …) and
context differences (command, host, CPU, GPU, driver, wz version, collectors, interval) are listed.

## 2. Data model (`schema/001_init.sql`)
`runs` (command, cwd, status, exit, clock calibration, env, conditions, output tails) ·
`metric_defs` (versioned registry snapshot) · `nodes` (run, device, process, function, dso, kernel,
memcpy, alloc_bucket) · `metrics` (value or status+reason, samples, error, def_version) ·
`events` (sample/span, t relative to `runs.mono_start_ns`) · `relations` (`part_of`, `child_of`).

Statuses: `ok`, `unknown`, `unsupported`, `denied`, `error`, `not_collected`.
`CHECK ((status = 'ok') = (value IS NOT NULL))`; every non-ok row has a reason; every registered
metric gets a row in every run.

## 3. Collectors
| Name | Default | Interfaces | Metrics |
|---|---|---|---|
| cpu | on | rusage, `/proc/<pid>/stat` | `time.cpu*`, `cpu.cores.*` |
| memory | on | rusage, `/proc/<pid>/status`, `/proc/meminfo` | `memory.rss.*`, `memory.swap.*`, `memory.page_faults*`, `memory.system.*` |
| gpu | on | NVML (dlopen) | `gpu.*` per device node |
| io | on | `/proc/self/io` around `wait4`, `/proc/<pid>/io` of orphans | `io.*` |
| network | on | `/proc/net/dev` (system-wide) | `network.*` |
| energy | on | powercap RAPL, NVML energy | `energy.*` |
| os | on | sched affinity, rusage, procfs | `os.*`, process nodes, `child_of` |
| instruction | on | `perf_event_open` HW counters (user space, inherited) | `instruction.*` except profile |
| profile | on | per-CPU inherited task-clock sampling at 1 kHz, `/proc/<pid>/maps`, ELF `.symtab`/`.dynsym` | `instruction.profile.*`, function/dso nodes |
| alloc | deep | `libwz_alloc.so` (LD_PRELOAD) | `memory.alloc.*`, alloc_bucket nodes |
| cuda | deep | `libwz_cuda.so` (CUDA_INJECTION64_PATH, CUPTI activity) | `cuda.*`, kernel/memcpy nodes, spans |

Full list with units, fidelity and limitations: `wz query --defs`.

### Probe output (per process, in the run's temp dir; not a stable interface)
- `alloc.<pid>`: `wz-alloc 1`, then `count|bytes|frees|live_peak|live_end <n>`, `bucket <log2> <n>`.
- `cuda.<pid>`: `wz-cuda 1`, `calib <cupti_ns> <mono_ns>`, `kernel <count> <ns> <min> <max> <name>`,
  `memcpy <kind> <count> <bytes> <ns>`, `active <ns>`, `dropped <n>`, `span <k|m> <start> <end> <name>`,
  `error <text>`.

## 4. Budgets
CLI: unlimited time, ≤ 100 repetitions, interval ≥ 10 ms, ≤ 50 000 events, ≤ 100 nodes per kind.
MCP: timeout ≤ 600 s, ≤ 10 repetitions, interval ≥ 20 ms, response ≤ 12 kB, ≤ 200 rows, SQL ≤ 2 s,
≤ 20 000 events, ≤ 50 nodes per kind, targets with `PR_SET_NO_NEW_PRIVS`.

## 5. Files and environment
`$WZ_DB` or `.wz/wz.db` (relative to the working directory); `$WZ_PROBE_PATH` overrides the probe
directory (default `<exe>/../lib/wz`). Install layout: `bin/wz`, `lib/wz/libwz_alloc.so`,
`lib/wz/libwz_cuda.so` (when built).
