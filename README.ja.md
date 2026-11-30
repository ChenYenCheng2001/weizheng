# weizheng (`wz`)

**コーディングエージェントは遅い原因を推測します。`wz` は実測して見せます。** どのプログラムでも、前にコマンドを一つ付けるだけ。時間、メモリ、ホット関数、前回からの変化がわかります。

[English](README.md) · [繁體中文](README.zh-TW.md) · 日本語 · [Русский](README.ru.md) · [Українська](README.uk.md) · [Español](README.es.md)

```console
$ wz run --repeat auto -- ./scan   # 変更前
time         wall 965 ms ±28 ms · cpu 957 ms ±28.9 ms
hot          94% memcpy · 3% [ntdll.dll] (no symbol) · 2% NtAllocateVirtualMemory

$ wz run --repeat auto -- ./scan   # 変更後
better  time.wall 961 ms -> 14.2 ms (-98.5%) p=0.000 n=10+10
~       memory.rss.peak 8.98 MiB -> 9.06 MiB (+0.957%) p=0.002 n=10+10
stdout: identical (63 B, sha256 a8d5449cfc7d)
```

## インストール（あなたとエージェントの両方に）

Windows（PowerShell）：

```powershell
irm https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.ps1 | iex
```

Linux（x86-64）：

```bash
curl -fsSL https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.sh | bash
```

ターミナルとエージェントを再起動し、エージェントにこう伝えます：

> `wz --rules` を実行し、出力された内容を一字一句そのまま、すべてのプロジェクトに適用される指示に保存してください。

以後、エージェントは `wz` で計測します。インストーラーはエージェントのファイルに触れません。管理者権限は不要で、内部に LLM はありません。[インストーラーが変更するもの（英語）](GUIDE.md#what-the-installer-changes)

## 効果はあるのか

同じエージェント（Claude Code、Haiku）に同じ最適化タスクを解かせた結果：

| | なし | `wz` あり | |
|---|---|---|---|
| コンテキストトークン、`matmul` | 169,892 | 73,994 | **−56%** |
| コンテキストトークン、`hotspot` | 117,497 | 83,103 | **−29%** |
| API リクエスト、`matmul` | 8.2 | 4.2 | **−49%** |
| API リクエスト、`hotspot` | 6.6 | 4.6 | **−30%** |

5 回の平均で、いずれも p < 0.05。別のラウンドでも同じ傾向で、すべての解が独立した検証に合格しました。小さなタスク 2 つ、モデル 1 種類での結果です：[方法と限界（英語）](BENCHMARKS.md)。

- **正確：** コミットごとに、答えのわかっているプログラムで検証しています。
- **軽い：** 計算プログラムの遅延は 1% 未満（Windows で計測）。
- **正直：** 計測できなかったものは理由とともに `?` と表示し、ゼロにはしません。

Windows と Linux に対応、NVIDIA GPU も計測：[記録する項目（英語）](GUIDE.md#what-it-records)。[Apache 2.0](LICENSE) · [ガイド（英語）](GUIDE.md) · [ベンチマーク（英語）](BENCHMARKS.md)
