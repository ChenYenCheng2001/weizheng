# weizheng (`wz`)

**A mirror for coding agents.**

weizheng (`wz`) is a lightweight, native performance observer designed for AI-assisted software optimization.

It unifies CPU, GPU, memory, I/O, energy, and instruction-level observations into a single queryable database, reducing the need for agents to invoke and interpret multiple profiling tools.

Measure. Query. Optimize. Compare. Repeat.

No LLM. No analysis engine. Just traceable performance facts.

[English](#english) · [繁體中文](#繁體中文)

## English

### Install

Download the archive for Windows or Linux (x86-64) from [Releases](https://github.com/ChenYenCheng2001/weizheng/releases). On macOS or another architecture, build from source. Extract the archive, add its `bin` directory to your `PATH`, and run `wz --version`. On Windows, you can also run `.\bin\wz.exe --version` from the extracted folder.

To build from source, use CMake 3.24+ and a C++20 compiler:

```bash
git clone https://github.com/ChenYenCheng2001/weizheng.git
cd weizheng
cmake -S . -B build/native -DCMAKE_BUILD_TYPE=Release -DWZ_BUILD_TESTS=OFF
cmake --build build/native --config Release
cmake --install build/native --config Release --prefix ./wz-install
```

On Windows with MinGW instead of Visual Studio, add `-G Ninja` to the first `cmake` command.

### Measure and compare

Try `wz collect -- whoami` to verify your setup. Then run both commands from the same project directory. Replace `./app` (`.\app.exe` on Windows) and its arguments with your workload. Build the original version, collect the baseline, then build the changed version and collect the candidate under the same conditions.

```bash
wz collect --label baseline --repeat 3 -- ./app --input sample.json
# Build the changed version before collecting the candidate.
wz collect --label candidate --repeat 3 -- ./app --input sample.json
wz diff baseline candidate
```

Read the changes alongside the verdict. For example, a candidate that takes less time but uses more peak memory can show a `trade-off`. To check how elapsed time was measured, run `wz query candidate --trace time.wall`.

You can also build, measure, and compare in one step. `--setup` runs once before the measurement and is not measured. If it fails, `wz` prints its output and records nothing. `--compare` adds the diff against the baseline, including whether the program's output is byte-identical:

```bash
wz collect --label candidate --setup 'make app' --compare baseline -- ./app --input sample.json
```

`wz run` takes the same options and prints only the essentials: status, output, time, CPU, memory, hot functions and the comparison. Its exit code is the program's, so it can replace `time` in a script.

### Use with an AI agent

Let the agent measure in the shell it already has, on the same platform as the program. Put this once in your personal agent instructions (for Claude Code, `~/.claude/CLAUDE.md`), or in a project's `AGENTS.md`. It names no project, build tool or folder:

```text
To measure a program, put `wz run --repeat 3 --` in front of the command you would run anyway, in any folder.
Measure once before the first change and again after each one. Build outside the measurement, in the same
shell command: BUILD && wz run --repeat 3 -- PROGRAM ARGS
It replaces `time`, repeat loops and output comparison: it prints time, memory, output and hot functions,
and what changed since the last run of the same command, including whether the output is identical.
Lines starting with `?` are unknowns, not zeros.
```

`wz` does not guess how a project is built or run, and it has no AI in it. It runs the command it is given the way your shell would (`PATH`, `.cmd` and `.bat` files, scripts with `#!`), keeps one database per project (an existing `.wz` folder above, else the repository root), and compares with the last successful run of exactly the same command in the same folder. Add `--label` and `--compare` to choose the runs yourself.

MCP is for clients without a shell: in the benchmark below it saved less than `wz run`. Configure your client to launch `wz mcp` over stdio. On Windows, point it at `wz.exe` to measure Windows programs. Use the Linux build inside WSL for Linux workloads. Available metrics depend on the platform, and the output explains missing observations.

To keep measurement cheap, Claude Code can hand it to the `wz-measure` subagent in [.claude/agents/wz-measure.md](.claude/agents/wz-measure.md). It runs on Haiku, measures with `wz run`, and has only Bash and file reading. It cannot edit code or start other agents, and it returns a short verdict. Copy the file into your project's `.claude/agents/`.

### What each platform records

| | Windows | Linux | macOS |
|---|---|---|---|
| Time, CPU time, peak memory, full-output comparison | yes | yes | yes |
| Hot functions | yes, 100 Hz (MinGW symbols, local PDB or exports) | yes, 1 kHz | no |
| Sampled memory and cores, page faults, processes, threads, network | yes | yes | no |
| I/O | bytes and operations of the program | also storage-layer bytes | no |
| NVIDIA GPU memory, utilization, power, energy | yes | yes | no |
| Hardware counters, heap probe | no | yes | no |
| CUDA tracing | no | when built with CUPTI (not in the release archive) | no |

Nothing needs administrator rights. Whatever is missing is listed as unknown or unsupported with the reason. On Windows, 32-bit programs are not profiled, and programs under about 10 ms of CPU time have no hot functions.

### Benchmarks

One host: WSL2 Ubuntu 24.04, 16 logical CPUs, RTX 3060 Ti, GCC 13. Every run is listed; none are left out.

**As released (round 8).** wz installed natively on Windows and on `PATH`; the agent gets the task and, for `wz run`, the snippet above in the project's `CLAUDE.md`. No personal settings or instructions are loaded, and nothing tells it how to build or measure. Haiku, n = 5 per cell, all 30 runs passed the judge. Change against an agent without wz (matmul · hotspot):

| How the agent uses wz | API requests | Tool calls | Context tokens | Cost | Wall time |
|---|---|---|---|---|---|
| `wz run` in the shell | −49% · −30% | −41% · −24% | −56% · −29% | −51% · −10% | −59% · −36% |
| MCP server | −41% · −27% | −22% · −21% | −46% · −22% | −43% · −10% | −56% · −50% |

Means of 5 runs. The differences in API requests and context tokens hold up in a permutation test (p < 0.05, not corrected for several comparisons). On hotspot, those in cost and tool calls do not, nor does the wall time of `wz run`. The speedups reached do not differ. Round 7, with a snippet that named the build and run commands and before the Windows build had hot functions, gave −44% · −34% context tokens for `wz run` and −26% · −28% for MCP. The snippet's sentence about building was reworded after round 8, because one run put the build inside the measurement. Two small tasks, one model, one host: read them as indications. Reproduce with `validation/agent/run_release.sh`.

**Earlier rounds (agent A/B).** These used wrapper scripts and hints in the prompt, and for Sonnet a personal instruction that sent shell commands to the background in both arms, which inflates the baseline. Treat them as history. Claude Code runs headless on two optimization tasks, `matmul` (≥ 3× faster, peak memory within +10%) and `hotspot` (≥ 5× faster, identical output). Both arms use the same model and prompt; the only difference is the wz MCP server. Arms are interleaved. An independent judge rebuilds the result, checks the output, and measures speedup and memory. Change of the wz arm relative to the baseline:

| Round | Model | n per task | Passed (both arms) | API requests | Tool calls | Context tokens | Wall time |
|---|---|---|---|---|---|---|---|
| 2 | Sonnet | 2 | 8/8 | −41% · −45% | +5% · +9% | −40% · −46% | −39% · −50% |
| 3 | Sonnet | 3 | 12/12 | −3% · −43% | +32% · +3% | +4% · −42% | −17% · −55% |
| 4 | Haiku | 3 | 12/12 | −10% · +21% | −5% · +32% | −7% · +26% | −40% · −21% |
| 5 | Haiku | 3 | 12/12 | +13% · +5% | +27% · +6% | +21% · +8% | −22% · −42% |

Pairs are matmul · hotspot. Round 1 ran before several fixes and is not shown. In short: every run passed in both arms, and wz shortened the loop in all eight task-rounds. It cut context tokens in four of eight, API requests in five and tool calls in one. Context follows API requests: 83–89% of it is the same prefix sent again with each request (correlation 0.99 over 52 runs). With Sonnet, wz removed the requests spent waiting for background commands. Haiku spends none on that, so the MCP overhead showed: one step per run to load the wz tool definitions, and edit and measurement never sent in the same request. `wz run` is aimed at that gap, since it measures inside the shell call the agent already makes. These are small toy tasks (n = 2–3), so read them as indications. Reproduce with `validation/agent/run.sh` (Linux) or `run_wsl.sh` (Windows + WSL), judged by `validation/agent/check.sh`.

**Real project check.** The batch simulation of a private game-engine project (C++20, Windows, about 7,000 lines) was measured with the native Windows build, against references that do not use wz. Wall time came to 1.67 s ± 15 ms, against 1.75–1.79 s from bash timing that also includes process start. wz's stdout SHA-256 matched `sha256sum`. wz also showed that 1 and 80 simulated fights both take about 1.7 s, so startup dominates. A light A/B on speeding that simulation up by 1.5× with identical output (Haiku, 50-turn cap, one run stalled and was excluded) had no passing run in either arm. One wz-arm run reached 3.49× but changed the output, and the independent judge rejected it. The task is too hard for that model and turn budget to compare the arms.

**Measurement accuracy.** Workloads with a known answer, checked in CI by `ctest -L validation`:

| Workload | Expected | Recorded |
|---|---|---|
| write + fsync 64 MiB | 67,108,864 B, 64 writes | 67,108,864 B, 64 writes |
| 100 CUDA kernel launches, 2 × 256 MiB host→device copies | 100 launches, 536,870,976 B | 100 launches, 536,870,976 B |
| 100,000 malloc/free | ≥ 100,000 | 100,014 (includes startup allocations) |
| two functions with a 75/25 CPU split | 0.75 / 0.25 | 0.742–0.757 / 0.241–0.258 |
| touch 256 MiB | ≥ 256 MiB peak RSS | 259 MiB |

**Overhead.** Median of 5 runs, workload wall time without and with wz: default collectors +1.4% (CPU, 4 threads), +3.2% (512 MiB memory), −0.7% (GPU). Opt-in collectors cost more: heap probe +59% on a loop that only calls malloc/free, CUDA tracing +14% on a launch-heavy loop.

## 繁體中文

**改完程式後，用同一個工作負載確認差異。** `wz` 會執行指定指令並回報經過時間、CPU 時間、記憶體峰值和其他可取得的指標。你可以檢查「跑得更快的版本是否也更耗記憶體」，或「這點差距是否可能只是每次執行的波動」。量測會依標籤儲存，方便從終端機或 AI agent 比較。

### 安裝

從 [Releases](https://github.com/ChenYenCheng2001/weizheng/releases) 下載 Windows 或 Linux（x86-64）的檔案；macOS 或其他架構請從原始碼建置。解壓後把 `bin` 目錄加到 `PATH`，用 `wz --version` 確認。在 Windows 也可以從解壓目錄執行 `.\bin\wz.exe --version`。要從原始碼建置，請用上方指令。在 Windows 使用 MinGW（而非 Visual Studio）時，第一個 `cmake` 指令請加上 `-G Ninja`。

### 量測與比較

先用 `wz collect -- whoami` 確認能量測。在同一個專案目錄，把 `./app --input sample.json` 換成你的工作負載。Windows 可使用 `.\app.exe`。先建置原版並收集 baseline，再建置改版，用相同條件收集 candidate。

```bash
wz collect --label baseline --repeat 3 -- ./app --input sample.json
# 建置改版後，再量測 candidate。
wz collect --label candidate --repeat 3 -- ./app --input sample.json
wz diff baseline candidate
```

結果會列出各項指標的變化。例如候選版更快，但記憶體峰值增加，可能會顯示 `trade-off`。想查經過時間如何量得，可執行 `wz query candidate --trace time.wall`。

也可以一步完成建置、量測與比較。`--setup` 會在量測前執行一次，不計入量測；失敗時 `wz` 會印出它的輸出，且不記錄任何結果。`--compare` 會附上與 baseline 的比較，並指出程式輸出是否逐位元組相同：

```bash
wz collect --label candidate --setup 'make app' --compare baseline -- ./app --input sample.json
```

`wz run` 接受相同的選項，只印出重點：狀態、輸出、耗時、CPU、記憶體、熱點函式與比較結果。它的結束碼就是程式的結束碼，可以在腳本裡直接取代 `time`。

### 交給 AI agent

讓 agent 在它原本就有的 shell 裡量測，並在目標程式所在的平台執行。把下面這段放進你個人的 agent 指示一次即可（Claude Code 是 `~/.claude/CLAUDE.md`），或放進專案的 `AGENTS.md`。裡面沒有專案名稱、建置工具或資料夾：

```text
要量測程式時，在原本就要執行的指令前面加上 `wz run --repeat 3 --`，在哪個資料夾都可以。
第一次修改前量一次，之後每次修改都量一次。建置放在量測之外、同一個 shell 指令裡：
BUILD && wz run --repeat 3 -- PROGRAM ARGS
它取代 `time`、重複執行的迴圈與輸出比對：會印出耗時、記憶體、輸出、熱點函式，
以及和上一次執行同一個指令相比的變化，包含輸出是否相同。
`?` 開頭的行是未知，不是零。
```

`wz` 不會猜專案怎麼建置或執行，裡面也沒有 AI。它照你的 shell 的方式執行收到的指令（`PATH`、`.cmd` 與 `.bat`、有 `#!` 的腳本），每個專案用一個資料庫（上層已有的 `.wz` 資料夾，否則是 repository 根目錄），並和同一個資料夾裡上一次成功執行的同一個指令比較。要自己指定比較對象時，用 `--label` 與 `--compare`。

MCP 適合沒有 shell 的 client：在下方的基準測試裡，它省得比 `wz run` 少。在 client 設定以 stdio 啟動 `wz mcp`。量測 Windows 程式時，請啟動原生 `wz.exe`。在 WSL 量測 Linux 程式時，請使用 Linux 版。可用的指標依平台而異，結果會說明未取得的指標。

想降低量測的用量，可在 Claude Code 把量測交給 [.claude/agents/wz-measure.md](.claude/agents/wz-measure.md) 的 `wz-measure` 子 agent。它使用 Haiku，以 `wz run` 量測，只有 Bash 與讀檔權限，不能改程式，也不能再啟動其他 agent，最後回傳簡短結論。把檔案複製到你專案的 `.claude/agents/` 即可。

### 各平台的量測範圍

| | Windows | Linux | macOS |
|---|---|---|---|
| 耗時、CPU 時間、記憶體峰值、完整輸出比對 | 有 | 有 | 有 |
| 熱點函式 | 有，100 Hz（MinGW 符號、本機 PDB 或匯出表） | 有，1 kHz | 無 |
| 記憶體與核心數取樣、page fault、程序、執行緒、網路 | 有 | 有 | 無 |
| I/O | 程式的位元組數與次數 | 另有儲存層位元組數 | 無 |
| NVIDIA GPU 記憶體、使用率、功率、能耗 | 有 | 有 | 無 |
| 硬體計數器、heap 探針 | 無 | 有 | 無 |
| CUDA 追蹤 | 無 | 用 CUPTI 建置時才有（發版套件不含） | 無 |

全部不需要系統管理員權限。沒有量到的項目會列為未知或不支援，並附上原因。在 Windows 上，32 位元程式不做熱點取樣；CPU 時間少於約 10 ms 的程式沒有熱點函式。

### 基準測試

全部在同一台主機上量測：WSL2 Ubuntu 24.04、16 個邏輯 CPU、RTX 3060 Ti、GCC 13。所有試跑都列出，沒有剔除。

**依發版方式使用（第 8 輪）。** 在 Windows 原生安裝 wz 並加入 `PATH`；agent 只拿到任務本身，`wz run` 組另把前面的片段放進專案的 `CLAUDE.md`。不載入任何個人設定或指示，也沒有告訴它怎麼建置或量測。Haiku，每格 n = 5，30 次全部通過驗收。相對於沒有 wz 的 agent（matmul · hotspot）：

| agent 使用 wz 的方式 | API 請求 | 工具呼叫 | Context tokens | 費用 | 總耗時 |
|---|---|---|---|---|---|
| shell 執行 `wz run` | −49% · −30% | −41% · −24% | −56% · −29% | −51% · −10% | −59% · −36% |
| MCP server | −41% · −27% | −22% · −21% | −46% · −22% | −43% · −10% | −56% · −50% |

數字是 5 次的平均。API 請求與 context tokens 的差異通過排列檢定（p < 0.05，未做多重比較校正）；hotspot 的費用與工具呼叫，以及 `wz run` 在 hotspot 的耗時，差異未達顯著。達到的加速倍率沒有差異。第 7 輪使用寫有建置與執行指令的片段，且 Windows 版還沒有熱點函式，`wz run` 的 context tokens 為 −44% · −34%，MCP 為 −26% · −28%。第 8 輪之後改寫了片段裡關於建置的句子，因為有一次試跑把建置放進量測。只有兩個小題目、一種模型、一台主機，請當作參考。重現方式：`validation/agent/run_release.sh`。

**較早的輪次（agent A/B）。** 這些輪次使用包裝腳本與提示詞裡的說明；Sonnet 的兩組還受到一條個人指示影響，把 shell 指令送到背景執行，使 baseline 偏高。請當作歷史紀錄。以 headless Claude Code 執行兩個優化任務：`matmul`（至少快 3 倍、記憶體峰值增加不超過 10%）與 `hotspot`（至少快 5 倍、輸出完全相同）。兩組使用相同的模型與提示詞，唯一差別是有沒有 wz MCP server，並交錯執行。由獨立的驗收腳本重新建置、檢查輸出、量測加速與記憶體。下表是 wz 組相對 baseline 的變化：

| 輪次 | 模型 | 每任務 n | 通過（兩組） | API 請求 | 工具呼叫 | Context tokens | 總耗時 |
|---|---|---|---|---|---|---|---|
| 2 | Sonnet | 2 | 8/8 | −41% · −45% | +5% · +9% | −40% · −46% | −39% · −50% |
| 3 | Sonnet | 3 | 12/12 | −3% · −43% | +32% · +3% | +4% · −42% | −17% · −55% |
| 4 | Haiku | 3 | 12/12 | −10% · +21% | −5% · +32% | −7% · +26% | −40% · −21% |
| 5 | Haiku | 3 | 12/12 | +13% · +5% | +27% · +6% | +21% · +8% | −22% · −42% |

每格依序為 matmul · hotspot。第 1 輪在多項修正之前執行，未列入。總結：兩組每次都通過；8 組任務輪次中，wz 全部縮短了循環時間，4 組降低了 context tokens，5 組減少 API 請求，只有 1 組減少工具呼叫。Context 取決於 API 請求數：83–89% 是每次請求都重送的相同前綴（52 次試跑的相關係數為 0.99）。在 Sonnet 上，wz 省下了等待背景指令的請求；Haiku 本來就沒有這項花費，於是看得到 MCP 的額外成本：每次試跑多一步載入 wz 的工具定義，而且修改程式與量測從未放在同一個請求。`wz run` 就是針對這個缺口設計的：它在 agent 原本就會發出的 shell 呼叫裡完成量測。這些是小型練習題，樣本小（n = 2–3），請當作參考。重現方式：Linux 用 `validation/agent/run.sh`，Windows + WSL 用 `run_wsl.sh`，由 `validation/agent/check.sh` 驗收。

**真實專案驗證。** 以 Windows 原生版量測一個私人遊戲引擎專案（C++20、Windows、約 7,000 行）的批次模擬，並對照不使用 wz 的參考值。wz 量到 1.67 s ± 15 ms，bash 計時（含啟動程序的時間）為 1.75–1.79 s；wz 記錄的輸出 SHA-256 與 `sha256sum` 一致。wz 也顯示模擬 1 場與 80 場都約 1.7 s，表示時間幾乎都花在啟動。另做了一輪輕量 A/B：把這個模擬加速 1.5 倍且輸出不變（Haiku、上限 50 回合，1 次停頓未計入），兩組都沒有通過。有一次 wz 組做到 3.49 倍，但改變了輸出，被獨立驗收腳本判為失敗。這題對該模型和回合上限來說太難，無法比較兩組。

**量測正確性。** 使用答案已知的工作負載，CI 以 `ctest -L validation` 檢查：

| 工作負載 | 預期 | 記錄值 |
|---|---|---|
| 寫入並 fsync 64 MiB | 67,108,864 B，64 次寫入 | 67,108,864 B，64 次寫入 |
| 100 次 CUDA kernel，2 × 256 MiB host→device 複製 | 100 次，536,870,976 B | 100 次，536,870,976 B |
| 100,000 次 malloc/free | ≥ 100,000 | 100,014（含啟動時配置） |
| CPU 比例 75/25 的兩個函式 | 0.75 / 0.25 | 0.742–0.757 / 0.241–0.258 |
| 觸碰 256 MiB | 記憶體峰值 ≥ 256 MiB | 259 MiB |

**觀測開銷。** 各跑 5 次取中位數，比較不經 wz 與經 wz 的耗時：預設收集器 +1.4%（CPU 4 執行緒）、+3.2%（512 MiB 記憶體）、−0.7%（GPU）。選用收集器較貴：heap 探針在只做 malloc/free 的迴圈上 +59%，CUDA 追蹤在大量 kernel 啟動的迴圈上 +14%。
