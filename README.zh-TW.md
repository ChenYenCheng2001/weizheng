# weizheng (`wz`)

**給 coding agent 的一面鏡子。** 在指令前面加上 `wz run --`，就會看到耗時、記憶體、熱點函式、程式輸出，以及和上一次執行相比的變化。

[English](README.md) · [基準測試（英文）](BENCHMARKS.md)

```console
$ g++ -O2 -o scan scan.cpp && wz run --repeat 3 -- ./scan        # 修改前
time         wall 904 ms ±2.96 ms · cpu 897 ms ±2.9 ms
memory 0%    rss.peak 9.17 MiB ±342 KiB
hot          94% memcpy · 2% main · 2% memcmp

$ g++ -O2 -o scan scan.cpp && wz run --repeat 3 -- ./scan        # 改一次之後
better  time.wall 904 ms -> 12.9 ms (-98.6%)
better  time.cpu 897 ms -> 14.5 ms (-98.4%)
same    memory.rss.peak 9.17 MiB -> 9.03 MiB (-1.55%)
verdict: improvement (5 better, 0 worse; 14 unchanged within ±5% or noise)
stdout: identical (63 B, sha256 a8d5449cfc7d)
```

以上是節錄的真實輸出。沒有 LLM、不用設定、不需要系統管理員權限：只有原生收集器，每個專案一個 SQLite 檔。

## 安裝

1. 從 [Releases](https://github.com/ChenYenCheng2001/weizheng/releases) 下載 Windows 或 Linux（x86-64）的檔案。
2. 解壓縮，把裡面的 `bin` 資料夾加到 `PATH`。
3. 執行 `wz --version`。

<details>
<summary>從原始碼建置（macOS、其他架構）</summary>

需要 CMake 3.24 以上與 C++20 編譯器。

```bash
git clone https://github.com/ChenYenCheng2001/weizheng.git
cd weizheng
cmake -S . -B build/native -DCMAKE_BUILD_TYPE=Release -DWZ_BUILD_TESTS=OFF
cmake --build build/native --config Release
cmake --install build/native --config Release --prefix ./wz-install
```

在 Windows 使用 MinGW（而非 Visual Studio）時，第一個 `cmake` 指令加上 `-G Ninja`。

</details>

## 使用

| 指令 | 用途 |
|---|---|
| `wz run -- ./app` | 量測，並和同一個資料夾裡上一次的同一個指令比較 |
| `wz run --repeat 3 -- ./app` | 同上，附平均與誤差，避免把波動當成變化 |
| `wz run --label old -- ./app` | 替這次執行命名，之後用 `--compare old` 比較 |
| `wz query last` | 上一次執行的所有紀錄 |
| `wz query last --node function` | 熱點函式 |
| `wz query last --trace time.wall` | 某個數字是怎麼量的、有什麼限制 |
| `wz diff last~1 last` | 兩次執行的所有差異 |
| `wz mcp` | stdio 的 MCP server |

- **任何指令都可以：** 程式、`npm test`、`python job.py`、腳本。管線與 `&&` 用 `wz run -- sh -c '...'`。
- **結束碼就是程式的結束碼**，可以在腳本裡直接取代 `time`。
- **`trade-off`** 表示有變好也有變差，變差的項目排在前面。
- **`?` 開頭的行是未知**，並附上原因，絕不是零。
- **紀錄放在哪裡：** 上層已有的 `.wz` 資料夾，否則是 repository 根目錄的 `.wz/wz.db`。Git 會忽略它。

## 交給 AI agent

把下面這段放進你個人的 agent 指示一次即可（Claude Code 是 `~/.claude/CLAUDE.md`），或放進專案的 `AGENTS.md`。裡面沒有專案名稱、建置工具或資料夾。

```text
要量測程式時，在原本就要執行的指令前面加上 `wz run --repeat 3 --`，在哪個資料夾都可以。
第一次修改前量一次，之後每次修改都量一次。建置放在量測之外、同一個 shell 指令裡：
BUILD && wz run --repeat 3 -- PROGRAM ARGS
它取代 `time`、重複執行的迴圈與輸出比對：會印出耗時、記憶體、輸出、熱點函式，
以及和上一次執行同一個指令相比的變化，包含輸出是否相同。
`?` 開頭的行是未知，不是零。
```

沒有 shell 的 agent 可以改用 MCP：讓 client 啟動 `wz mcp`。

## 有用嗎？

讓 Claude Code（Haiku）在有和沒有 `wz` 的情況下各解兩個優化任務，`wz` 照上面的方式安裝。每格 5 次，30 次全部通過獨立驗收。

| 相對於沒有 `wz` | matmul | hotspot |
|---|---|---|
| Context tokens | −56% | −29% |
| API 請求 | −49% | −30% |
| 總耗時 | −59% | −36%（可能只是巧合） |
| 費用 | −51% | −10%（可能只是巧合） |

agent 達到的加速倍率沒有差異。只有兩個小題目、一種模型、一台主機：[細節與限制（英文）](BENCHMARKS.md)。

## 量測範圍

| | Windows | Linux | macOS |
|---|---|---|---|
| 耗時、CPU 時間、記憶體峰值、輸出比對 | ✓ | ✓ | ✓ |
| 熱點函式 | ✓ 100 Hz | ✓ 1 kHz | |
| 記憶體與核心數隨時間的變化、page fault、程序、執行緒、網路、I/O | ✓ | ✓ | |
| NVIDIA GPU 記憶體、使用率、功率、能耗 | ✓ | ✓ | |
| 硬體計數器、heap 探針 | | ✓ | |
| CUDA kernel 與複製 | | 僅限用 CUPTI 建置 | |

在 Windows 上，32 位元程式與 CPU 時間少於約 10 ms 的程式沒有熱點函式。

## 授權

[Apache 2.0](LICENSE)
