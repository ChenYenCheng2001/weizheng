# weizheng (`wz`)

**A mirror for coding agents.**

weizheng (`wz`) is a lightweight, native performance observer designed for AI-assisted software optimization.

It unifies CPU, GPU, memory, I/O, energy, and instruction-level observations into a single queryable database, reducing the need for agents to invoke and interpret multiple profiling tools.

Measure. Query. Optimize. Compare. Repeat.

No LLM. No analysis engine. Just traceable performance facts.

[English](#english) · [繁體中文](#繁體中文)

## English

### Install

Download the archive for your OS and architecture from [Releases](https://github.com/ChenYenCheng2001/weizheng/releases) when available. Extract it, add its `bin` directory to your `PATH`, and run `wz --version`. On Windows, you can also run `.\bin\wz.exe --version` from the extracted folder.

To build from source, use CMake 3.24+ and a C++20 compiler:

```bash
git clone https://github.com/ChenYenCheng2001/weizheng.git
cd weizheng
cmake -S . -B build/native -DCMAKE_BUILD_TYPE=Release -DWZ_BUILD_TESTS=OFF
cmake --build build/native --config Release
cmake --install build/native --config Release --prefix ./wz-install
```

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

Give an agent with terminal access the exact workload and ask it to run `wz` on the same platform as the program. For example:

> Measure `./app --input sample.json` three times with `wz` and report elapsed time, peak memory, and any missing measurements.

For MCP, configure your client to launch `wz mcp` over stdio. On Windows, point it at `wz.exe` to measure Windows programs. Use the Linux build inside WSL for Linux workloads. Available metrics depend on the platform, and the output explains missing observations.

To keep measurement cheap, Claude Code can hand it to the `wz-measure` subagent in [.claude/agents/wz-measure.md](.claude/agents/wz-measure.md). It runs on Haiku, measures with `wz run`, and has only Bash and file reading. It cannot edit code or start other agents, and it returns a short verdict. Copy the file into your project's `.claude/agents/`.

### Benchmarks

One host: WSL2 Ubuntu 24.04, 16 logical CPUs, RTX 3060 Ti, GCC 13. Every run is listed; none are left out.

**Agent A/B.** Claude Code runs headless on two optimization tasks, `matmul` (≥ 3× faster, peak memory within +10%) and `hotspot` (≥ 5× faster, identical output). Both arms use the same model and prompt; the only difference is the wz MCP server. Arms are interleaved. An independent judge rebuilds the result, checks the output, and measures speedup and memory. Change of the wz arm relative to the baseline:

| Round | Model | n per task | Passed (both arms) | Tool calls | Context tokens | Wall time |
|---|---|---|---|---|---|---|
| 2 | Sonnet | 2 | 8/8 | +5% · +9% | −40% · −46% | −39% · −50% |
| 3 | Sonnet | 3 | 12/12 | +32% · +3% | +4% · −42% | −17% · −55% |
| 4 | Haiku | 3 | 12/12 | −5% · +32% | −7% · +26% | −40% · −21% |
| 5 | Haiku | 3 | 12/12 | +27% · +6% | +21% · +8% | −22% · −42% |

Pairs are matmul · hotspot. Round 1 ran before several fixes and is not shown. In short: every run passed in both arms, and wz shortened the loop in all eight task-rounds. It cut context tokens in four of eight and tool calls in one of eight. A breakdown of the calls explains why: each wz call replaced about one shell call, and the MCP client spent one extra call per run loading the wz tool definitions. `wz run` is aimed at that gap, since it measures inside the shell call the agent already makes. These are small toy tasks (n = 2–3), so read them as indications. Reproduce with `validation/agent/run.sh` (Linux) or `run_wsl.sh` (Windows + WSL), judged by `validation/agent/check.sh`.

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

有發版套件時，從 [Releases](https://github.com/ChenYenCheng2001/weizheng/releases) 下載對應作業系統和 CPU 架構的檔案。解壓後把 `bin` 目錄加到 `PATH`，用 `wz --version` 確認。在 Windows 也可以從解壓目錄執行 `.\bin\wz.exe --version`。要從原始碼建置，請用上方指令。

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

把量測指令交給有終端機權限的 agent，請它在目標程式所在的平台執行 `wz`。例如：

> 用 `wz` 量測 `./app --input sample.json` 三次，回報經過時間、記憶體峰值，以及未取得的指標。

使用 MCP 時，在 client 設定以 stdio 啟動 `wz mcp`。量測 Windows 程式時，請啟動原生 `wz.exe`。在 WSL 量測 Linux 程式時，請使用 Linux 版。可用的指標依平台而異，結果會說明未取得的指標。

想降低量測的用量，可在 Claude Code 把量測交給 [.claude/agents/wz-measure.md](.claude/agents/wz-measure.md) 的 `wz-measure` 子 agent。它使用 Haiku，以 `wz run` 量測，只有 Bash 與讀檔權限，不能改程式，也不能再啟動其他 agent，最後回傳簡短結論。把檔案複製到你專案的 `.claude/agents/` 即可。

### 基準測試

全部在同一台主機上量測：WSL2 Ubuntu 24.04、16 個邏輯 CPU、RTX 3060 Ti、GCC 13。所有試跑都列出，沒有剔除。

**Agent A/B。** 以 headless Claude Code 執行兩個優化任務：`matmul`（至少快 3 倍、記憶體峰值增加不超過 10%）與 `hotspot`（至少快 5 倍、輸出完全相同）。兩組使用相同的模型與提示詞，唯一差別是有沒有 wz MCP server，並交錯執行。由獨立的驗收腳本重新建置、檢查輸出、量測加速與記憶體。下表是 wz 組相對 baseline 的變化：

| 輪次 | 模型 | 每任務 n | 通過（兩組） | 工具呼叫 | Context tokens | 總耗時 |
|---|---|---|---|---|---|---|
| 2 | Sonnet | 2 | 8/8 | +5% · +9% | −40% · −46% | −39% · −50% |
| 3 | Sonnet | 3 | 12/12 | +32% · +3% | +4% · −42% | −17% · −55% |
| 4 | Haiku | 3 | 12/12 | −5% · +32% | −7% · +26% | −40% · −21% |
| 5 | Haiku | 3 | 12/12 | +27% · +6% | +21% · +8% | −22% · −42% |

每格依序為 matmul · hotspot。第 1 輪在多項修正之前執行，未列入。總結：兩組每次都通過；8 組任務輪次中，wz 全部縮短了循環時間，4 組降低了 context tokens，只有 1 組減少工具呼叫。拆解呼叫後可以看出原因：每次 wz 呼叫大約只抵掉一次 shell 呼叫，而 MCP client 每次試跑還要多花一次呼叫載入 wz 的工具定義。`wz run` 就是針對這個缺口設計的：它在 agent 原本就會發出的 shell 呼叫裡完成量測。這些是小型練習題，樣本小（n = 2–3），請當作參考。重現方式：Linux 用 `validation/agent/run.sh`，Windows + WSL 用 `run_wsl.sh`，由 `validation/agent/check.sh` 驗收。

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
