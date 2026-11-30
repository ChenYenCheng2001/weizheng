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
| Context tokens，`matmul` | 169,892 | 73,994 | **−56%** |
| Context tokens，`hotspot` | 117,497 | 83,103 | **−29%** |
| API 請求，`matmul` | 8.2 | 4.2 | **−49%** |
| API 請求，`hotspot` | 6.6 | 4.6 | **−30%** |

5 次平均，每一項 p < 0.05。另一輪結果一致，每個解法都通過獨立驗收。只有兩個小題目、一種模型：[方法與限制（英文）](BENCHMARKS.md)。

- **準：** 每次提交都用已知答案的程式驗證。
- **輕：** 純計算程式慢不到 1%（在 Windows 量測）。
- **誠實：** 量不到的標 `?` 並寫明原因，不會當成零。

支援 Windows 與 Linux，含 NVIDIA GPU：[量測範圍（英文）](GUIDE.md#what-it-records)。[Apache 2.0](LICENSE) · [使用說明（英文）](GUIDE.md) · [基準測試（英文）](BENCHMARKS.md)
