# weizheng (`wz`)

**Coding agent 用猜的，`wz` 讓它看見。** 在任何程式前面加一個指令：耗時、記憶體、熱點函式，以及和上一次相比改變了什麼。

[English](README.md) · 繁體中文 · [日本語](README.ja.md) · [Русский](README.ru.md) · [Українська](README.uk.md) · [Español](README.es.md)

```console
$ wz run --repeat auto -- ./scan   # 修改前
time         wall 965 ms ±28 ms · cpu 957 ms ±28.9 ms
hot          94% memcpy · 3% [ntdll.dll] (no symbol) · 2% NtAllocateVirtualMemory

$ wz run --repeat auto -- ./scan   # 修改後
better  time.wall 961 ms -> 14.2 ms (-98.5%) p=0.000 n=10+10
~       memory.rss.peak 8.98 MiB -> 9.06 MiB (+0.957%) p=0.002 n=10+10
stdout: identical (63 B, sha256 a8d5449cfc7d)
```

## 安裝，你和 agent 一起裝好

Windows（PowerShell）：

```powershell
irm https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.ps1 | iex
```

Linux（x86-64）：

```bash
curl -fsSL https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.sh | bash
```

重新啟動終端機和 agent，然後告訴 agent：

> 執行 `wz --rules`，把印出的內容一字不改地存進你適用於所有專案的指示。

之後它就會用 `wz` 量測。安裝程式不會動你的 agent 檔案。不需要系統管理員權限、裡面沒有 LLM。[安裝程式會改動什麼（英文）](GUIDE.md#what-the-installer-changes)

## 有用嗎？

同一個 agent（Claude Code，Haiku）、同樣的優化任務：

| | 沒有 | 有 `wz` | |
|---|---|---|---|
| Context tokens，`matmul` | 143,327 | 74,001 | **−48%** |
| Context tokens，`hotspot` | 146,609 | 71,951 | **−51%** |
| API 請求，`matmul` | 7.1 | 4.2 | **−42%** |
| API 請求，`hotspot` | 8.0 | 4.0 | **−50%** |
| 耗時，`matmul` | 123 秒 | 37 秒 | **−70%** |
| 耗時，`hotspot` | 46 秒 | 19 秒 | **−60%** |

其中一部分時間是**少做驗證**：沒有 `wz` 時，Agent 在 6 次 `hotspot` 試跑中全部都測了其他輸入；有 `wz` 時是 0 次。每個完成的程式在沒人要求的輸入上都正確。還沒有和「其他工具加同樣規則」的 Agent [比較過](BENCHMARKS.md)。

6 次平均（`matmul` 沒有 `wz` 是 7 次），v0.3.0。計畫在第一次執行前就定好，每一項差異在 Holm 校正後都是 p < 0.05。額度用完，原定 80 次只跑了 25 次，跑完的每一次都通過獨立驗收。達到的加速沒有顯著差異，但 `matmul` 有 `wz` 是 11.0 倍、沒有是 15.7 倍（p = 0.35），省下的時間可能有一部分是少做了優化。先前一輪在 tokens 和請求數上結果一致。只有兩個小題目、一種模型、一台電腦：[方法與限制（英文）](BENCHMARKS.md)。

- **準：** 每次提交都用已知答案的程式驗證。
- **Windows 上的額外負擔：** 少用記憶體的計算程式慢不到 1%；吃記憶體的程式，取樣會讓時間偏差最多 +15% 到 −29%（[詳情](BENCHMARKS.md#overhead)）。`--only cpu,memory` 不取樣。
- **誠實：** 量不到的標 `?` 並寫明原因，不會當成零。

支援 Windows 與 Linux，含 NVIDIA GPU：[量測範圍（英文）](GUIDE.md#what-it-records)。[Apache 2.0](LICENSE) · [使用說明（英文）](GUIDE.md) · [基準測試（英文）](BENCHMARKS.md)
