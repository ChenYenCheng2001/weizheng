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
| Context tokens, `matmul` | 169,892 | 73,994 | **−56%** |
| Context tokens, `hotspot` | 117,497 | 83,103 | **−29%** |
| API requests, `matmul` | 8.2 | 4.2 | **−49%** |
| API requests, `hotspot` | 6.6 | 4.6 | **−30%** |

Means of 5 runs, each p < 0.05. A separate round gave the same picture, and every solution passed an independent check. Two small tasks, one model: [method and limits](BENCHMARKS.md).

- **Accurate:** checked against programs with known answers on every commit.
- **Light:** under 1% slower on a computation, measured on Windows.
- **Honest:** what it could not measure is marked `?` with the reason, never zero.

Windows and Linux, with NVIDIA GPU support: [what it records](GUIDE.md#what-it-records). [Apache 2.0](LICENSE) · [Guide](GUIDE.md) · [Benchmarks](BENCHMARKS.md)
