# weizheng (`wz`)

**A performance mirror for coding agents.** One command before any program: time, memory, hot functions, and what changed since the last run.

English · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · [Русский](README.ru.md) · [Українська](README.uk.md) · [Español](README.es.md)

```console
$ wz run --repeat auto -- ./scan   # before one edit
time         wall 965 ms ±28 ms · cpu 957 ms ±28.9 ms
hot          94% memcpy · 3% [ntdll.dll] (no symbol) · 2% NtAllocateVirtualMemory

$ wz run --repeat auto -- ./scan   # after it
better  time.wall 961 ms -> 14.2 ms (-98.5%) p<0.001 n=10+10
~       memory.rss.peak 8.98 MiB -> 9.06 MiB (+0.957%) p=0.002 n=10+10
stdout: identical (63 B, sha256 a8d5449cfc7d)
```

## Install, for you and your agent

Windows (PowerShell):

```powershell
irm https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.ps1 | iex
```

Linux (x86-64):

```bash
curl -fsSL https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.sh | bash
```

Restart your terminal and your agent, then tell the agent:

> Run `wz --rules` and save what it prints in your instructions for all projects, word for word.

From then on it measures with `wz`. The installer does not touch your agent's files. No administrator rights, no LLM inside. [What it changes](GUIDE.md#what-the-installer-changes)

## Does it help?

**On real projects, no saving is shown.** In [round 17](BENCHMARKS.md), planned before its first run, Claude Code (Haiku) was told only the goal, with no word about measuring, on slow code in three open-source projects (sqlparse, Python-Markdown, lexbor), 144 runs. With `wz` it used 5% less context than without rules and without `wz` (95% interval −20% to +11%, p = 0.57); by project +3%, +21% and −31%. Every run, with or without `wz`, passed an independent check, reached about the same speedup, and timed the program before its first change: the agent measured without being told to. Found afterwards: on the two Python projects `wz`, and the memory helper of the hyperfine agents, had measured only the launcher of Python, so the memory these agents reported there is wrong (fixed in v0.4.0, below).

**Nor once `wz` names Python functions.** In [round 20](BENCHMARKS.md), planned before its first run, the v0.4.0 build named the function of the upstream fix on the same two Python projects (goal only, 160 runs). Agents with `wz` ran a profiler of their own before their first change in 14 of 80 runs, against 80 of 80 without; context was −4.2% (95% interval −11.7% to +3.8%, p = 0.33). Every run passed.

On two small, single-file tasks, where the prompt orders the agent to measure, there is one:

| | without | with `wz` | |
|---|---|---|---|
| Context tokens, `matmul` | 171,842 | 83,135 | **−52%** |
| Context tokens, `hotspot` | 135,443 | 85,121 | **−37%** |
| API requests, `matmul` | 8.2 | 4.6 | **−44%** |
| API requests, `hotspot` | 7.5 | 4.7 | **−38%** |
| Wall time, `matmul` | 107 s | 49 s | **−54%** |
| Wall time, `hotspot` | 45 s | 28 s | **−39%** |

**On a larger task (7 files, 220 lines) no saving is shown.** In [round 15](BENCHMARKS.md), 20 runs each, agents with `wz` used 14% less context, 15% fewer requests and 12% less time than agents without rules; against hyperfine with fitted rules it was 13%, 10% and 5% *more* time. None of the six differences holds after correction.

**Much of this is probably not special to `wz`.** An agent with hyperfine, a small memory helper and rules fitted to them needed about the same ([round 14](BENCHMARKS.md), 20 runs each): context and requests were 12–14% lower with `wz`, no difference in time is shown, and none of the six differences holds after correction. Much of the saving seems to come from telling an agent how to measure; `wz` brings that in one install, with memory, hot functions and output comparison built in.

Part of the time is **checking less**: agents ran the program on other inputs in 17 of 20 `hotspot` runs without `wz`, in 5 of 20 with it. Every finished program was right on inputs nobody asked for.

Means of 20 runs, v0.4.0, Windows. Without `wz` means no rules, with hyperfine installed. The plan was fixed before the first run, every difference in the table has p < 0.05 after Holm correction (`hotspot` wall time rests partly on two long runs), and every run passed an independent check. `matmul` got 11.0× without `wz` and 9.0× with it (p = 0.15); over rounds 9–12, 11× or more came in 13 of 47 runs without `wz` and 6 of 66 with it (post hoc, p = 0.012), so part of the time saved may be optimization not done. **A repeat with the next build** ([round 18](BENCHMARKS.md), 20 runs each) gave context −37% and −46%, requests −38% and −39%, `matmul` time −53%, all holding; `hotspot` time −17% did not hold, so that row is not shown to be repeatable. The rule was then changed in the open, before any further run, to wall time pooled over both tasks; under it, [round 19](BENCHMARKS.md) (20 runs each, the build released as v0.4.0) met it: context −34% and −43%, requests −35% and −37%, wall time −40% pooled, every run passing. Two small tasks, one model, one machine: [method and limits](BENCHMARKS.md).

- **Accurate:** checked against programs with known answers on every commit; the GPU ones on a machine with a GPU, which CI does not have ([numbers](BENCHMARKS.md#measurement-accuracy)). **Fixed in v0.4.0:** on Windows, Microsoft Store Python started by another program (a venv, `sh -c`, `py`) ran outside what `wz` observed, so CPU time, memory and hot functions were those of the launcher, without a `?` (found in round 17, [details](BENCHMARKS.md)). Such processes are now found and counted, and a note names them; one that ends within about 20 ms can still be missed without a note. **Fixed in v0.5.0:** on Linux, a program smaller than `wz` itself (about 22 MiB with NVIDIA's library loaded) got the peak memory of `wz` (`true`: 21.7 MiB, now 1.1 MiB), without a `?` ([details](BENCHMARKS.md#measurement-accuracy)).
- **Overhead**, against no `wz`, 60 paired runs on Windows: the timed runs of `--repeat` are not sampled, +0.1% to +0.2% on a native loop and +0.2% to +2% on a Python loop; a single run is sampled while timed, +1.1% to +1.3% and +2% to +3%. On a memory-bound program sampling changed the time by up to +15% and −29% ([details](BENCHMARKS.md#overhead)). `--only cpu,memory` does not sample. On Linux (WSL2), 60 paired runs: a single run +0.6% on the native loop and +1.7% on the Python loop, unsampled 0.0% and +0.9% (within noise).
- **Honest:** what it could not measure is marked `?` with the reason, never zero, except the short-lived processes just named.

Windows and Linux, with NVIDIA GPU support: [what it records](GUIDE.md#what-it-records). [Apache 2.0](LICENSE) · [Guide](GUIDE.md) · [Benchmarks](BENCHMARKS.md)
