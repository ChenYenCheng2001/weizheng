# weizheng (`wz`)

**A mirror for coding agents.** Put `wz run --` in front of a command. You get its time, memory, hot functions and output, and what changed since the last time you ran it.

[繁體中文](README.zh-TW.md) · [Benchmarks](BENCHMARKS.md)

```console
$ g++ -O2 -o scan scan.cpp && wz run --repeat 3 -- ./scan        # before
time         wall 904 ms ±2.96 ms · cpu 897 ms ±2.9 ms
memory 0%    rss.peak 9.17 MiB ±342 KiB
hot          94% memcpy · 2% main · 2% memcmp

$ g++ -O2 -o scan scan.cpp && wz run --repeat 3 -- ./scan        # after one edit
better  time.wall 904 ms -> 12.9 ms (-98.6%)
better  time.cpu 897 ms -> 14.5 ms (-98.4%)
same    memory.rss.peak 9.17 MiB -> 9.03 MiB (-1.55%)
verdict: improvement (5 better, 0 worse; 14 unchanged within ±5% or noise)
stdout: identical (63 B, sha256 a8d5449cfc7d)
```

Real output, shortened. No LLM, no configuration, no administrator rights: native collectors and one SQLite file per project.

## Install

1. Download the archive for Windows or Linux (x86-64) from [Releases](https://github.com/ChenYenCheng2001/weizheng/releases).
2. Extract it and add its `bin` folder to your `PATH`.
3. Run `wz --version`.

<details>
<summary>Build from source (macOS, other architectures)</summary>

Needs CMake 3.24+ and a C++20 compiler.

```bash
git clone https://github.com/ChenYenCheng2001/weizheng.git
cd weizheng
cmake -S . -B build/native -DCMAKE_BUILD_TYPE=Release -DWZ_BUILD_TESTS=OFF
cmake --build build/native --config Release
cmake --install build/native --config Release --prefix ./wz-install
```

On Windows with MinGW instead of Visual Studio, add `-G Ninja` to the first `cmake` command.

</details>

## Use

| Command | What it does |
|---|---|
| `wz run -- ./app` | Measure, and compare with the last run of the same command in the same folder |
| `wz run --repeat 3 -- ./app` | The same with mean ± spread, so that noise is not taken for a change |
| `wz run --label old -- ./app` | Name a run; later `--compare old` compares with it |
| `wz query last` | Everything recorded for the last run |
| `wz query last --node function` | Hot functions |
| `wz query last --trace time.wall` | How a number was measured, and its limits |
| `wz diff last~1 last` | Every change between two runs |
| `wz mcp` | MCP server over stdio |

- **Any command works:** programs, `npm test`, `python job.py`, scripts. For pipes and `&&`, use `wz run -- sh -c '...'`.
- **The exit code is the program's**, so `wz run` can replace `time` in a script.
- **A `trade-off` verdict** means something got better and something got worse. The worse lines come first.
- **Lines starting with `?` are unknown**, with the reason. They are never zero.
- **Where runs are kept:** `.wz/wz.db` in an existing `.wz` folder above you, else in the repository root. Git ignores it.

## Use with an AI agent

Add this once to your personal agent instructions (Claude Code: `~/.claude/CLAUDE.md`) or to a project's `AGENTS.md`. It names no project, build tool or folder.

```text
To measure a program, put `wz run --repeat 3 --` in front of the command you would run anyway, in any folder.
Measure once before the first change and again after each one. Build outside the measurement, in the same
shell command: BUILD && wz run --repeat 3 -- PROGRAM ARGS
It replaces `time`, repeat loops and output comparison: it prints time, memory, output and hot functions,
and what changed since the last run of the same command, including whether the output is identical.
Lines starting with `?` are unknowns, not zeros.
```

An agent without a shell can use MCP instead: let the client start `wz mcp`.

## Does it help?

Claude Code (Haiku) solved two optimization tasks with and without `wz`, installed as described above. 5 runs per cell; all 30 passed an independent check.

| Change against no `wz` | matmul | hotspot |
|---|---|---|
| Context tokens | −56% | −29% |
| API requests | −49% | −30% |
| Wall time | −59% | −36% (could be chance) |
| Cost | −51% | −10% (could be chance) |

The speedups the agent reached did not differ. Two small tasks, one model, one host: [details and limits](BENCHMARKS.md).

## What it records

| | Windows | Linux | macOS |
|---|---|---|---|
| Time, CPU time, peak memory, output comparison | ✓ | ✓ | ✓ |
| Hot functions | ✓ 100 Hz | ✓ 1 kHz | |
| Memory and cores over time, page faults, processes, threads, network, I/O | ✓ | ✓ | |
| NVIDIA GPU memory, utilization, power, energy | ✓ | ✓ | |
| Hardware counters, heap probe | | ✓ | |
| CUDA kernels and copies | | built with CUPTI only | |

On Windows, 32-bit programs and programs under about 10 ms of CPU time have no hot functions.

## License

[Apache 2.0](LICENSE)
