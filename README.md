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
| Context tokens, `matmul` | 143,327 | 74,001 | **−48%** |
| Context tokens, `hotspot` | 146,609 | 71,951 | **−51%** |
| API requests, `matmul` | 7.1 | 4.2 | **−42%** |
| API requests, `hotspot` | 8.0 | 4.0 | **−50%** |
| Wall time, `matmul` | 123 s | 37 s | **−70%** |
| Wall time, `hotspot` | 46 s | 19 s | **−60%** |

Means of 6 runs (7 for `matmul` without `wz`), v0.3.0. The plan was fixed before the first run; every difference has p < 0.05 after Holm correction. A usage limit stopped it at 25 of 80 runs, and every run that finished passed an independent check. The speedups reached do not differ significantly, but `matmul` got 11.0× with `wz` and 15.7× without (p = 0.35), so part of the time saved may be optimization not done. An earlier round agreed on tokens and requests. Two small tasks, one model, one machine: [method and limits](BENCHMARKS.md).

- **Accurate:** checked against programs with known answers on every commit.
- **Overhead on Windows:** under 1% on a computation that uses little memory; on a memory-bound one, sampling changed the time by up to +15% and −29% ([details](BENCHMARKS.md#overhead)). `--only cpu,memory` does not sample.
- **Honest:** what it could not measure is marked `?` with the reason, never zero.

Windows and Linux, with NVIDIA GPU support: [what it records](GUIDE.md#what-it-records). [Apache 2.0](LICENSE) · [Guide](GUIDE.md) · [Benchmarks](BENCHMARKS.md)
