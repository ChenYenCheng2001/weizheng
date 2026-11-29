# weizheng (`wz`)

**Coding agent 用猜的，`wz` 讓它看見。** 在任何程式前面加一個指令：耗時、記憶體、熱點函式，以及和上一次相比改變了什麼。

[English](README.md) · 繁體中文 · [日本語](README.ja.md) · [Русский](README.ru.md) · [Українська](README.uk.md) · [Español](README.es.md)

```console
$ wz run --repeat 3 -- ./scan      # 修改前
time         wall 904 ms ±2.96 ms · cpu 897 ms ±2.9 ms
hot          94% memcpy · 2% main · 2% memcmp

$ wz run --repeat 3 -- ./scan      # 修改後
better  time.wall 904 ms -> 12.9 ms (-98.6%) ±2.97 ms
same    memory.rss.peak 9.17 MiB -> 9.03 MiB (-1.55%) ±342 KiB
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

重新啟動 agent，Claude Code 就會在每個專案用 `wz` 量測。不用設定、不需要系統管理員權限、裡面沒有 LLM。[安裝程式會改動什麼（英文）](GUIDE.md#what-the-installer-changes)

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
