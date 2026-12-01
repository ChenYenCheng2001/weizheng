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

同一個 agent（Claude Code，Haiku），同樣兩個小的單檔優化題目：

| | 沒有 | 有 `wz` | |
|---|---|---|---|
| Context tokens，`matmul` | 171,842 | 83,135 | **−52%** |
| Context tokens，`hotspot` | 135,443 | 85,121 | **−37%** |
| API 請求，`matmul` | 8.2 | 4.6 | **−44%** |
| API 請求，`hotspot` | 7.5 | 4.7 | **−38%** |
| 耗時，`matmul` | 107 秒 | 49 秒 | **−54%** |
| 耗時，`hotspot` | 45 秒 | 28 秒 | **−39%** |

**在較大的題目（7 個檔案、220 行）上，看不出節省。** [第 15 輪（英文）](BENCHMARKS.md)各 20 次：有 `wz` 的 Agent 比沒有規則的少用 14% context、15% 請求、12% 時間；對「有配合規則的 hyperfine」則是 13%、10%，時間反而多 5%。六項差異在校正後沒有一項成立。

**其中很多很可能不是 `wz` 獨有的。** 另一種 Agent 用 hyperfine、一個小的記憶體工具，以及配合它們的規則，需要的資源差不多（[第 14 輪，英文](BENCHMARKS.md)，各 20 次）：有 `wz` 時 context 與請求少 12–14%，時間看不出差異，六項差異在校正後沒有一項成立。很大一部分的節省，看起來來自「教 Agent 怎麼量」；`wz` 一次安裝就帶來這些，並內建記憶體、熱點函式和輸出比對。

其中一部分時間是**少做驗證**：沒有 `wz` 時，Agent 在 20 次 `hotspot` 試跑中有 17 次測了其他輸入；有 `wz` 時是 5 次。每個完成的程式在沒人要求的輸入上都正確。

20 次平均，v0.4.0，Windows。「沒有 `wz`」是沒有規則、但裝有 hyperfine。計畫在第一次執行前就定好，表中每一項差異在 Holm 校正後都是 p < 0.05（`hotspot` 耗時有一部分靠兩次特別久的試跑），每一次都通過獨立驗收。`matmul` 沒有 `wz` 是 11.0 倍、有是 9.0 倍（p = 0.15）；第 9–12 輪合計，達到 11 倍以上的試跑，沒有 `wz` 是 47 次中 13 次，有是 66 次中 6 次（事後分析，p = 0.012），所以省下的時間可能有一部分是少做了優化。只有兩個小題目、一種模型、一台電腦：[方法與限制（英文）](BENCHMARKS.md)。

- **準：** 每次提交都用已知答案的程式驗證。
- **Windows 上的額外負擔：** 少用記憶體的計算程式慢不到 1%；吃記憶體的程式，取樣會讓時間偏差最多 +15% 到 −29%（[詳情](BENCHMARKS.md#overhead)）。`--only cpu,memory` 不取樣。
- **誠實：** 量不到的標 `?` 並寫明原因，不會當成零。

支援 Windows 與 Linux，含 NVIDIA GPU：[量測範圍（英文）](GUIDE.md#what-it-records)。[Apache 2.0](LICENSE) · [使用說明（英文）](GUIDE.md) · [基準測試（英文）](BENCHMARKS.md)
