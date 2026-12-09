# weizheng (`wz`)

**給 coding agent 的效能鏡子。** 在任何程式前面加一個指令：耗時、記憶體、熱點函式，以及和上一次相比改變了什麼。

[English](README.md) · 繁體中文 · [日本語](README.ja.md) · [Русский](README.ru.md) · [Українська](README.uk.md) · [Español](README.es.md)

```console
$ wz run --repeat auto -- ./scan   # 修改前
time         wall 965 ms ±28 ms · cpu 957 ms ±28.9 ms
hot          94% memcpy · 3% [ntdll.dll] (no symbol) · 2% NtAllocateVirtualMemory

$ wz run --repeat auto -- ./scan   # 修改後
better  time.wall 961 ms -> 14.2 ms (-98.5%) p<0.001 n=10+10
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

**在真實專案上，看不出節省。** [第 17 輪（英文）](BENCHMARKS.md)的計畫在第一次執行前就定好：Claude Code（Haiku）只拿到目標，沒有要求它量測，題目是三個開源專案（sqlparse、Python-Markdown、lexbor）裡的慢程式，共 144 次。有 `wz` 比「沒有規則也沒有 `wz`」少用 5% context（95% 區間 −20% 到 +11%，p = 0.57）；分專案是 +3%、+21%、−31%。不論有沒有 `wz`，每一次都通過獨立驗收、加速倍數差不多，而且都在第一次改程式之前就量了時間：沒人要求，Agent 也會量。事後發現：在兩個 Python 專案上，`wz` 和 hyperfine 組用的記憶體工具都只量到 Python 的啟動器，所以這些 Agent 在那裡回報的記憶體是錯的（v0.4.0 已修正，見下方）。

**`wz` 指出 Python 函式之後，還是看不出。** [第 20 輪（英文）](BENCHMARKS.md)的計畫在第一次執行前就定好：同樣兩個 Python 專案、只給目標，共 160 次；v0.4.0 會指出上游修正的那個函式。有 `wz` 的 Agent 在第一次改程式前自己跑 profiler 的，80 次中有 14 次，沒有 `wz` 是 80 次全部；context −4.2%（95% 區間 −11.7% 到 +3.8%，p = 0.33）。每一次都通過驗收。

在兩個小的單檔題目上（提示要求 Agent 量測）則有節省：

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

20 次平均，v0.4.0，Windows。「沒有 `wz`」是沒有規則、但裝有 hyperfine。計畫在第一次執行前就定好，表中每一項差異在 Holm 校正後都是 p < 0.05（`hotspot` 耗時有一部分靠兩次特別久的試跑），每一次都通過獨立驗收。`matmul` 沒有 `wz` 是 11.0 倍、有是 9.0 倍（p = 0.15）；第 9–12 輪合計，達到 11 倍以上的試跑，沒有 `wz` 是 47 次中 13 次，有是 66 次中 6 次（事後分析，p = 0.012），所以省下的時間可能有一部分是少做了優化。**用下一版重做一次**（[第 18 輪，英文](BENCHMARKS.md)，各 20 次）：context −37% 與 −46%、請求 −38% 與 −39%、`matmul` 耗時 −53%，都成立；`hotspot` 耗時 −17% 不成立，所以這一列不能說可以重現。之後在下一次執行前公開改了規則，耗時改成兩題合併檢定；依新規則，[第 19 輪（英文）](BENCHMARKS.md)（各 20 次，即發布為 v0.4.0 的版本）達標：context −34% 與 −43%、請求 −35% 與 −37%、兩題合併耗時 −40%，每一次都通過。只有兩個小題目、一種模型、一台電腦：[方法與限制（英文）](BENCHMARKS.md)。

- **準：** 每次提交都用已知答案的程式驗證；GPU 的部分 CI 沒有 GPU，改在有 GPU 的機器上驗證（[數字](BENCHMARKS.md#measurement-accuracy)）。**v0.4.0 已修正：** 在 Windows 上，由別的程式（venv、`sh -c`、`py`）啟動的 Microsoft Store 版 Python 跑在 `wz` 觀測範圍之外，CPU 時間、記憶體、熱點函式都是啟動器的，而且沒有標 `?`（第 17 輪發現，[詳情（英文）](BENCHMARKS.md)）。現在會找到並計入這類程序，並用一行 note 指名；約 20 ms 內就結束的仍可能漏掉，而且不會提示。**v0.5.0 已修正：** 在 Linux 上，比 `wz` 自己小的程式（載入 NVIDIA 函式庫時約 22 MiB），峰值記憶體顯示的是 `wz` 的，而且沒有標 `?`（`true` 為 21.7 MiB，現在 1.1 MiB；[詳情（英文）](BENCHMARKS.md#measurement-accuracy)）。
- **額外負擔**（對照沒有 `wz`，Windows 上 60 組配對）：`--repeat` 的計時執行不取樣，原生迴圈 +0.1% 到 +0.2%、Python 迴圈 +0.2% 到 +2%；單次執行邊計時邊取樣，+1.1% 到 +1.3% 與 +2% 到 +3%。吃記憶體的程式，取樣會讓時間偏差最多 +15% 到 −29%（[詳情](BENCHMARKS.md#overhead)）。`--only cpu,memory` 不取樣。Linux（WSL2，60 組配對）：單次執行原生迴圈 +0.6%、Python 迴圈 +1.7%，不取樣時 0.0% 與 +0.9%（在雜訊內）。
- **誠實：** 量不到的標 `?` 並寫明原因，不會當成零；例外是上面提到的短命程序。

支援 Windows 與 Linux，含 NVIDIA GPU：[量測範圍（英文）](GUIDE.md#what-it-records)。[Apache 2.0](LICENSE) · [使用說明（英文）](GUIDE.md) · [基準測試（英文）](BENCHMARKS.md)
