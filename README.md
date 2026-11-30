# weizheng (`wz`)

**Coding agents guess what is slow. `wz` shows them.** One command before any program: time, memory, hot functions, and what changed since the last run.

English · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · [Русский](README.ru.md) · [Українська](README.uk.md) · [Español](README.es.md)

```console
$ wz run --repeat auto -- ./scan   # before one edit
time         wall 965 ms ±28 ms · cpu 957 ms ±28.9 ms
hot          94% memcpy · 3% [ntdll.dll] (no symbol) · 2% NtAllocateVirtualMemory

$ wz run --repeat auto -- ./scan   # after it
better  time.wall 961 ms -> 14.2 ms (-98.5%) p=0.000 n=10+10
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

The same agent (Claude Code, Haiku) on the same optimization tasks:

| | without | with `wz` | |
|---|---|---|---|
| Context tokens, `matmul` | 143,327 | 74,001 | **−48%** |
| Context tokens, `hotspot` | 146,609 | 71,951 | **−51%** |
| API requests, `matmul` | 7.1 | 4.2 | **−42%** |
| API requests, `hotspot` | 8.0 | 4.0 | **−50%** |
| Wall time, `matmul` | 123 s | 37 s | **−70%** |
| Wall time, `hotspot` | 46 s | 19 s | **−60%** |

Part of that time is **checking less**: without `wz`, agents ran the program on other inputs in 6 of 6 `hotspot` runs; with it, in 0 of 6. Every finished program was right on inputs nobody asked for. An agent with other tools and the same rules [has not been compared yet](BENCHMARKS.md).

Means of 6 runs (7 for `matmul` without `wz`), v0.3.0. The plan was fixed before the first run; every difference has p < 0.05 after Holm correction. A usage limit stopped it at 25 of 80 runs, and every run that finished passed an independent check. The speedups reached do not differ significantly, but `matmul` got 11.0× with `wz` and 15.7× without (p = 0.35), so part of the time saved may be optimization not done. An earlier round agreed on tokens and requests. Two small tasks, one model, one machine: [method and limits](BENCHMARKS.md).

- **Accurate:** checked against programs with known answers on every commit.
- **Overhead on Windows:** under 1% on a computation that uses little memory; on a memory-bound one, sampling changed the time by up to +15% and −29% ([details](BENCHMARKS.md#overhead)). `--only cpu,memory` does not sample.
- **Honest:** what it could not measure is marked `?` with the reason, never zero.

Windows and Linux, with NVIDIA GPU support: [what it records](GUIDE.md#what-it-records). [Apache 2.0](LICENSE) · [Guide](GUIDE.md) · [Benchmarks](BENCHMARKS.md)
