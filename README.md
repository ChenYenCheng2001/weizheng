# weizheng (`wz`)

[English](#english) · [繁體中文](#繁體中文)

## English

**Measure what changed after a code change.** `wz` runs a workload and reports elapsed time, CPU time, peak memory, and other available metrics. Use it to check whether a faster version also uses more memory, or whether a small change is hard to distinguish from run-to-run variation. Saved runs can be compared by label from a terminal or an AI agent.

### Install

Run in Linux or Ubuntu on WSL2. You need CMake 3.24+, Ninja, and a C++20 compiler.

```bash
git clone https://github.com/ChenYenCheng2001/weizheng.git
cd weizheng
cmake --preset ci
cmake --build --preset ci
cmake --install build/ci --prefix "$HOME/.local"
export PATH="$HOME/.local/bin:$PATH"
wz --version
```

### Measure and compare

Run both commands from the same project directory. Replace `./app` and its arguments with your workload. Build the original version, collect the baseline, then build the changed version and collect the candidate under the same conditions.

```bash
wz collect --label baseline --repeat 3 -- ./app --input sample.json
# Build the changed version before collecting the candidate.
wz collect --label candidate --repeat 3 -- ./app --input sample.json
wz diff baseline candidate
```

Read the changes alongside the verdict. For example, a candidate that takes less time but uses more peak memory can show a `trade-off`. To check how elapsed time was measured, run `wz query candidate --trace time.wall`.

### Use with an AI agent

Give an agent with terminal access the exact workload and ask it to run `wz` in Linux or WSL. For example:

> Measure `./app --input sample.json` three times with `wz` and report elapsed time, peak memory, and any missing measurements.

For MCP, configure your client to launch `wz mcp` over stdio. If the client runs on Windows, launch it through `wsl.exe -d Ubuntu -- /home/YOUR_USER/.local/bin/wz mcp` and use Linux paths for the workload and working directory.

## 繁體中文

**改完程式後，用同一個工作負載確認差異。** `wz` 會執行指定指令並回報經過時間、CPU 時間、記憶體峰值和其他可取得的指標。你可以檢查「跑得更快的版本是否也更耗記憶體」，或「這點差距是否可能只是每次執行的波動」。量測會依標籤儲存，方便從終端機或 AI agent 比較。

### 安裝

請在 Linux 或 WSL2 的 Ubuntu 執行。需要 CMake 3.24 以上、Ninja 和支援 C++20 的編譯器。執行上方的安裝指令，最後用 `wz --version` 確認。

### 量測與比較

在同一個專案目錄，把 `./app --input sample.json` 換成你的工作負載。先建置原版並收集 baseline，再建置改版，用相同條件收集 candidate。

```bash
wz collect --label baseline --repeat 3 -- ./app --input sample.json
# 建置改版後，再量測 candidate。
wz collect --label candidate --repeat 3 -- ./app --input sample.json
wz diff baseline candidate
```

結果會列出各項指標的變化。例如候選版更快，但記憶體峰值增加，可能會顯示 `trade-off`。想查經過時間如何量得，可執行 `wz query candidate --trace time.wall`。

### 交給 AI agent

把量測指令交給有終端機權限的 agent，請它在 Linux 或 WSL 執行 `wz`。例如：

> 用 `wz` 量測 `./app --input sample.json` 三次，回報經過時間、記憶體峰值，以及未取得的指標。

使用 MCP 時，在 client 設定以 stdio 啟動 `wz mcp`。若 client 在 Windows 上，改用 `wsl.exe -d Ubuntu -- /home/YOUR_USER/.local/bin/wz mcp`，並以 Linux 路徑指定工作目錄和量測對象。
