# Guide

## Commands

| Command | What it does |
|---|---|
| `wz run -- ./app` | Measure, and compare with the last run of the same command in the same folder |
| `wz run --repeat auto -- ./app` | As many repetitions as a decision needs, so that noise is not taken for a change |
| `wz run --repeat 20 -- ./app` | Exactly 20 repetitions |
| `wz run --label old -- ./app` | Name a run; later `--compare old` compares with it |
| `wz query last` | Everything recorded for the last run |
| `wz query last --node function` | Hot functions |
| `wz query last --trace time.wall` | How a number was measured, and its limits |
| `wz diff last~1 last` | Every change between two runs |
| `wz mcp` | MCP server over stdio, for agents without a shell |

- **Any command works:** programs, `npm test`, `python job.py`, scripts. `wz` starts what your shell would. For pipes and `&&`, use `wz run -- sh -c '...'`.
- **The exit code is the program's**, so `wz run` can replace `time` in a script.
- **Verdicts** are about wall time, CPU time and peak memory of the program, and nothing else. Other changes are listed with a `*`. `trade-off` means one of them got better and another worse.
- **A change counts** as asv decides it: the medians differ by a factor of 1.1 (about 10%) and the Mann-Whitney U test gives p < 0.002. Each line shows `p` and the repetitions of both runs; `~` means no difference beyond noise, `few` that there were too few repetitions to tell.
- **`--repeat auto`** takes 10 repetitions (7 when they exceed 20 s, 30 s at most). A command slower than about 4 s gets too few to tell, and the verdict says so.
- **Lines starting with `?` are unknown**, with the reason and, after `->`, where the observation could come from. They are never zero.
- **Where runs are kept:** `.wz/wz.db` in an existing `.wz` folder above you, else in the repository root. Git ignores it.

## What it records

| | Windows | Linux | macOS |
|---|---|---|---|
| Time, CPU time, peak memory, output comparison | ✓ | ✓ | ✓ |
| Hot functions | ✓ 100 Hz | ✓ 1 kHz | |
| Memory and cores over time, page faults, processes, threads, network, I/O | ✓ | ✓ | |
| NVIDIA GPU memory, utilization, power, energy | ✓ | ✓ | |
| GPU memory and engine time of the program, any vendor | ✓ | | |
| CPU package energy (whole system) | where the machine reports it | usually root only | |
| Hardware counters, heap probe | | ✓ | |
| CUDA kernels and copies | | built with CUPTI only | |

On Windows, 32-bit programs and programs under about 10 ms of CPU time have no hot functions.

## What the installer changes

| | Windows | Linux |
|---|---|---|
| Program | `%LOCALAPPDATA%\weizheng` | `~/.local/bin/wz`, `~/.local/lib/wz`, `~/.local/share/weizheng` |
| `PATH` | adds the `bin` folder to your user `PATH` | nothing; it tells you if `~/.local/bin` is missing |
| Claude Code, if you have it | `~/.claude/rules/wz.md` | `~/.claude/rules/wz.md` |

To uninstall, delete these and the `PATH` entry. Other agents: add the text of [agent/wz.md](agent/wz.md) to their instructions. The installer checks the archive against its published SHA-256. Set `WZ_NO_AGENT=1` or, on Windows, `WZ_NO_PATH=1` to skip a step.

## Build from source

CMake 3.24+ and a C++20 compiler:

```bash
git clone https://github.com/ChenYenCheng2001/weizheng.git
cd weizheng
cmake -S . -B build/native -DCMAKE_BUILD_TYPE=Release -DWZ_BUILD_TESTS=OFF
cmake --build build/native --config Release
cmake --install build/native --config Release --prefix ./wz-install
```

On Windows with MinGW instead of Visual Studio, add `-G Ninja` to the first `cmake` command.
