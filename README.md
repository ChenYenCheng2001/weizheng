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

### Use with an AI agent

Give an agent with terminal access the exact workload and ask it to run `wz` on the same platform as the program. For example:

> Measure `./app --input sample.json` three times with `wz` and report elapsed time, peak memory, and any missing measurements.

For MCP, configure your client to launch `wz mcp` over stdio. On Windows, point it at `wz.exe` to measure Windows programs. Use the Linux build inside WSL for Linux workloads. Available metrics depend on the platform, and the output explains missing observations.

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

### 交給 AI agent

把量測指令交給有終端機權限的 agent，請它在目標程式所在的平台執行 `wz`。例如：

> 用 `wz` 量測 `./app --input sample.json` 三次，回報經過時間、記憶體峰值，以及未取得的指標。

使用 MCP 時，在 client 設定以 stdio 啟動 `wz mcp`。量測 Windows 程式時，請啟動原生 `wz.exe`。在 WSL 量測 Linux 程式時，請使用 Linux 版。可用的指標依平台而異，結果會說明未取得的指標。
