# Guide

## Commands

| Command | What it does |
|---|---|
| `wz run -- ./app` | Measure, and compare with the last run of the same command in the same folder |
| `wz run --repeat auto -- ./app` | As many repetitions as a decision needs, so that noise is not taken for a change |
| `wz run --repeat 20 -- ./app` | 20 timed repetitions, and one more for hot functions |
| `wz run --label old -- ./app` | Name a run; later `--compare old` compares with it |
| `wz run --tee -- ./app` | Show the program's own output while it runs; the report goes to stderr |
| `wz run --ignore-output '[0-9.]+ ms' -- ./app` | Text that matches does not count when outputs are compared |
| `wz query last` | Everything recorded for the last run |
| `wz query last --node function` | Hot functions |
| `wz query last --trace time.wall` | How a number was measured, and its limits |
| `wz diff last~1 last` | Every change between two runs |
| `wz mcp` | MCP server over stdio, for agents without a shell |

- **Any command works:** programs, `npm test`, `python job.py`, scripts. `wz` starts what your shell would. For pipes and `&&`, use `wz run -- sh -c '...'`.
- **The exit code is the program's**, so `wz run` can replace `time` in a script. The program gets an empty input, and writes to files instead of your terminal; `--tee` copies them to you, for the first repetition.
- **`--ignore-output`** drops the matching text, not the line around it, and searches the first 1,000 characters of each line. Both runs need the same expression. What is stored and shown is the whole output.
- **`--result out.json`** compares a file the program writes with the last run: `identical`, `equal` or `differs`. JSON is compared by value, with `--rtol` and `--atol` as tolerances (as Python's `math.isclose`; both 0 by default), other files by their bytes. A file the run did not write is `unknown`, not `identical`.
- **Verdicts** are about wall time, CPU time and peak memory of the program, and nothing else. Other changes are listed with a `*`. `trade-off` means one of them got better and another worse.
- **A change counts** as asv decides it: the medians differ by a factor of 1.1 (about 10%) and the Mann-Whitney U test gives p < 0.002. Each line shows `p` and the repetitions of both runs; `~` means no difference beyond noise, `few` that there were too few repetitions to tell.
- **`--repeat auto`** takes 10 repetitions, or 4 and more once they exceed 3 s and a comparison can be decided, 30 s at most. A slow command can end with too few to tell, and the verdict says so.
- **Hot functions** come from one more run of the command that is not timed, because sampling changes the time. A single run (no `--repeat`) is timed while sampling, and wz says so.
- **`stdout: identical`** is about this command and its input. It is not a test of the program: run other inputs where the result must stay correct.
- **Lines starting with `?` are unknown**, with the reason and, after `->`, where the observation could come from. They are never zero.
- **Where runs are kept:** `.wz/wz.db` in an existing `.wz` folder above you, else in the repository root. Git ignores it.

## What it records

| | Windows | Linux | macOS |
|---|---|---|---|
| Time, CPU time, peak memory, output comparison | ✓ | ✓ | ✓ |
| Hot functions | ✓ 100 Hz | ✓ 1 kHz | |
| Hot Python functions | ✓ CPython 3.13, 3.14 | ✓ CPython 3.12 and later, with frame pointers | |
| Memory and cores over time, page faults, processes, threads, network, I/O | ✓ | ✓ | |
| NVIDIA GPU memory, utilization, power, energy | ✓ | ✓ | |
| GPU memory and engine time of the program, any vendor | ✓ | | |
| CPU package energy (whole system) | where the machine reports it | usually root only | |
| Hardware counters, heap probe | | ✓ | |
| CUDA kernels and copies (`--deep=cuda`) | | ✓ with libcupti (CUDA toolkit, or pip as with PyTorch) | |
| Other programs on the GPU during a run | | ✓ (WSL: only programs inside it) | |

On Windows, 32-bit programs and programs under about 10 ms of CPU time have no hot functions.

**GPU programs:** hot functions are where the CPU spends its time, often the CUDA driver waiting for the GPU. With `--repeat`, a program that used the GPU gets a `kernels` line, the three kernels and copies that take the most time, from the run for hot functions, which is not timed (not when `--only` chooses the collectors); a single run says that `--deep=cuda` shows them. It needs libcupti, which it looks for next to the program's CUDA runtime, in the CUDA toolkit and in pip's `nvidia/cuda_cupti`; set `WZ_CUPTI` to its path if it is elsewhere. When another program has a CUDA context on the same GPU while the program has one, a `!` line names it, and a comparison with a run without it says so. Under WSL, NVML leaves programs out of its process list at times, so none seen is reported as unknown there, not as none.

**Python on Windows:** hot functions are the Python functions of the program, read from outside while the sampled thread is stopped, as py-spy does; nothing is loaded into Python. A function's share includes the C code it calls (a regular expression, a NumPy call), not the Python functions it calls. Only CPython 3.13 and 3.14 with the GIL publish where to read; with another Python the hot functions are the interpreter's own and a note says so.

**Python on Linux:** the program gets `PYTHONPERFSUPPORT=1`, so CPython 3.12 and later call each Python function through a small trampoline and list them in `/tmp/perf-PID.map`, as for `perf`; wz deletes those files after the run. A sample counts for the innermost Python function on its call chain, so the share includes the C code it calls, as on Windows; names have no line number. The call chain needs a Python built with frame pointers (Ubuntu 24.04, Fedora 38 and later); without them, or before 3.12, the hot functions are the interpreter's own and a note says so. The trampolines make Python calls slower, so a single run, which is timed while sampled, is slower too (see [overhead](BENCHMARKS.md#overhead)); with `--repeat`, only the untimed run has them. If `PYTHONPERFSUPPORT` is set already, wz leaves it and its files alone.

## What the installer changes

| | Windows | Linux |
|---|---|---|
| Program | `%LOCALAPPDATA%\weizheng` | `~/.local/bin/wz`, `~/.local/lib/wz`, `~/.local/share/weizheng` |
| `PATH` | adds the `bin` folder to your user `PATH` | nothing; it tells you if `~/.local/bin` is missing |

Nothing else: the files of your agent are left alone. To uninstall, delete these and the `PATH` entry. The installer checks the archive against its published SHA-256. Releases after v0.4.0 also carry a signed record of the commit and workflow that built each archive: `gh attestation verify ARCHIVE --repo ChenYenCheng2001/weizheng`. On Windows, set `WZ_NO_PATH=1` to keep your `PATH` as it is.

**Your agent:** `wz --rules` prints [how to use `wz`](agent/wz.md), in ten lines. Let the agent save it in its own instructions, or do it yourself (Claude Code: `~/.claude/rules/wz.md`). Versions up to 0.3.0 wrote that file for you; replace it after an update.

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
