# weizheng (`wz`)

**Coding agents guess what is slow. `wz` shows them.** One command before any program: time, memory, hot functions, and what changed since the last run.

English · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · [Русский](README.ru.md) · [Українська](README.uk.md) · [Español](README.es.md)

```console
$ wz run --repeat 3 -- ./scan      # before one edit
time         wall 904 ms ±2.96 ms · cpu 897 ms ±2.9 ms
hot          94% memcpy · 2% main · 2% memcmp

$ wz run --repeat 3 -- ./scan      # after it
better  time.wall 904 ms -> 12.9 ms (-98.6%) ±2.97 ms
same    memory.rss.peak 9.17 MiB -> 9.03 MiB (-1.55%) ±342 KiB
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

Restart your agent. Claude Code now measures with `wz` in every project. No configuration, no administrator rights, no LLM inside. [What it changes](GUIDE.md#what-the-installer-changes)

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
