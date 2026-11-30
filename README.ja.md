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
| コンテキストトークン、`matmul` | 143,327 | 74,001 | **−48%** |
| コンテキストトークン、`hotspot` | 146,609 | 71,951 | **−51%** |
| API リクエスト、`matmul` | 7.1 | 4.2 | **−42%** |
| API リクエスト、`hotspot` | 8.0 | 4.0 | **−50%** |
| 所要時間、`matmul` | 123 秒 | 37 秒 | **−70%** |
| 所要時間、`hotspot` | 46 秒 | 19 秒 | **−60%** |

この時間の一部は**検証を減らしたこと**による。`wz` なしでは 6 回の `hotspot` すべてで他の入力も試したが、`wz` ありでは 0 回。完成したプログラムはすべて、頼まれていない入力でも正しかった。他のツールと同じルールを使うエージェントとの[比較はまだない](BENCHMARKS.md)。

6 回の平均（`wz` なしの `matmul` は 7 回）、v0.3.0。計画は最初の実行前に固定し、どの差も Holm 補正後に p < 0.05 です。利用上限により 80 回中 25 回で停止しましたが、完了した実行はすべて独立した検証に合格しました。得られた高速化に有意差はありませんが、`matmul` は `wz` ありで 11.0 倍、なしで 15.7 倍（p = 0.35）でした。短縮した時間の一部は、行われなかった最適化かもしれません。以前のラウンドもトークンとリクエスト数では同じ結果でした。小さなタスク 2 つ、モデル 1 種類、1 台での結果です：[方法と限界（英語）](BENCHMARKS.md)。

- **正確：** コミットごとに、答えのわかっているプログラムで検証しています。
- **Windows での負荷：** メモリをあまり使わない計算では 1% 未満。メモリ律速のプログラムでは、サンプリングにより時間が最大 +15% から −29% ずれた（[詳細](BENCHMARKS.md#overhead)）。`--only cpu,memory` ならサンプリングしない。
- **正直：** 計測できなかったものは理由とともに `?` と表示し、ゼロにはしません。

Windows と Linux に対応、NVIDIA GPU も計測：[記録する項目（英語）](GUIDE.md#what-it-records)。[Apache 2.0](LICENSE) · [ガイド（英語）](GUIDE.md) · [ベンチマーク（英語）](BENCHMARKS.md)
