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
| コンテキストトークン、`matmul` | 171,842 | 83,135 | **−52%** |
| コンテキストトークン、`hotspot` | 135,443 | 85,121 | **−37%** |
| API リクエスト、`matmul` | 8.2 | 4.6 | **−44%** |
| API リクエスト、`hotspot` | 7.5 | 4.7 | **−38%** |
| 所要時間、`matmul` | 107 秒 | 49 秒 | **−54%** |
| 所要時間、`hotspot` | 45 秒 | 28 秒 | **−39%** |

これの**多くはおそらく `wz` だけのものではない。** hyperfine、小さなメモリ計測ツール、それに合わせたルールを持つエージェントも、ほぼ同じだけで済んだ（[ラウンド 14、英語](BENCHMARKS.md)、各 20 回）。`wz` ありのほうがコンテキストとリクエストは 12〜14% 少なく、時間に差は見られず、補正後に成り立つ差は 6 つ中 0 だった。節約の多くは、測り方をエージェントに教えることから来ていると見られる。`wz` はそれを一度のインストールでまとめ、メモリ、ホット関数、出力の比較を内蔵する。

所要時間の一部は**検証を減らしたこと**による。`wz` なしでは 20 回の `hotspot` のうち 17 回で他の入力も試したが、`wz` ありでは 5 回。完成したプログラムはすべて、頼まれていない入力でも正しかった。

20 回の平均、v0.4.0、Windows。「なし」はルールなしで、hyperfine は導入済み。計画は最初の実行前に固定し、表のどの差も Holm 補正後に p < 0.05 です（`hotspot` の所要時間は一部、長い 2 回の実行に依存）。すべての実行が独立した検証に合格しました。`matmul` は `wz` なしで 11.0 倍、ありで 9.0 倍（p = 0.15）。ラウンド 9〜12 を合わせると、11 倍以上は `wz` なしで 47 回中 13 回、ありで 66 回中 6 回（事後分析、p = 0.012）なので、短縮した時間の一部は行われなかった最適化かもしれません。小さなタスク 2 つ、モデル 1 種類、1 台での結果です：[方法と限界（英語）](BENCHMARKS.md)。

- **正確：** コミットごとに、答えのわかっているプログラムで検証しています。
- **Windows での負荷：** メモリをあまり使わない計算では 1% 未満。メモリ律速のプログラムでは、サンプリングにより時間が最大 +15% から −29% ずれた（[詳細](BENCHMARKS.md#overhead)）。`--only cpu,memory` ならサンプリングしない。
- **正直：** 計測できなかったものは理由とともに `?` と表示し、ゼロにはしません。

Windows と Linux に対応、NVIDIA GPU も計測：[記録する項目（英語）](GUIDE.md#what-it-records)。[Apache 2.0](LICENSE) · [ガイド（英語）](GUIDE.md) · [ベンチマーク（英語）](BENCHMARKS.md)
