# weizheng (`wz`)

**ИИ-агенты гадают, что работает медленно. `wz` показывает.** Одна команда перед любой программой: время, память, горячие функции и что изменилось с прошлого запуска.

[English](README.md) · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · Русский · [Українська](README.uk.md) · [Español](README.es.md)

```console
$ wz run --repeat 3 -- ./scan      # до правки
time         wall 904 ms ±2.96 ms · cpu 897 ms ±2.9 ms
hot          94% memcpy · 2% main · 2% memcmp

$ wz run --repeat 3 -- ./scan      # после правки
better  time.wall 904 ms -> 12.9 ms (-98.6%) ±2.97 ms
same    memory.rss.peak 9.17 MiB -> 9.03 MiB (-1.55%) ±342 KiB
stdout: identical (63 B, sha256 a8d5449cfc7d)
```

## Установка для вас и вашего агента

Windows (PowerShell):

```powershell
irm https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.ps1 | iex
```

Linux (x86-64):

```bash
curl -fsSL https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.sh | bash
```

Перезапустите агента. Теперь Claude Code измеряет с помощью `wz` в каждом проекте. Без настройки, без прав администратора, без LLM внутри. [Что меняет установщик (англ.)](GUIDE.md#what-the-installer-changes)

## Есть ли польза?

Один и тот же агент (Claude Code, Haiku), одни и те же задачи оптимизации:

| | без `wz` | с `wz` | |
|---|---|---|---|
| Токены контекста, `matmul` | 169 892 | 73 994 | **−56%** |
| Токены контекста, `hotspot` | 117 497 | 83 103 | **−29%** |
| Запросы к API, `matmul` | 8,2 | 4,2 | **−49%** |
| Запросы к API, `hotspot` | 6,6 | 4,6 | **−30%** |

Среднее по 5 запускам, везде p < 0,05. Отдельный раунд дал ту же картину, и каждое решение прошло независимую проверку. Две небольшие задачи, одна модель: [метод и ограничения (англ.)](BENCHMARKS.md).

- **Точно:** при каждом коммите проверяется на программах с известным ответом.
- **Легко:** вычисление замедляется менее чем на 1% (измерено в Windows).
- **Честно:** что не удалось измерить, отмечено `?` с причиной, а не нулём.

Windows и Linux, с поддержкой GPU NVIDIA: [что записывается (англ.)](GUIDE.md#what-it-records). [Apache 2.0](LICENSE) · [Руководство (англ.)](GUIDE.md) · [Бенчмарки (англ.)](BENCHMARKS.md)
