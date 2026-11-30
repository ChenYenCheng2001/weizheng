# weizheng (`wz`)

**ИИ-агенты гадают, что работает медленно. `wz` показывает.** Одна команда перед любой программой: время, память, горячие функции и что изменилось с прошлого запуска.

[English](README.md) · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · Русский · [Українська](README.uk.md) · [Español](README.es.md)

```console
$ wz run --repeat auto -- ./scan   # до правки
time         wall 965 ms ±28 ms · cpu 957 ms ±28.9 ms
hot          94% memcpy · 3% [ntdll.dll] (no symbol) · 2% NtAllocateVirtualMemory

$ wz run --repeat auto -- ./scan   # после правки
better  time.wall 961 ms -> 14.2 ms (-98.5%) p=0.000 n=10+10
~       memory.rss.peak 8.98 MiB -> 9.06 MiB (+0.957%) p=0.002 n=10+10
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

Перезапустите терминал и агента и скажите агенту:

> Выполни `wz --rules` и дословно сохрани вывод в своих инструкциях для всех проектов.

После этого он измеряет с помощью `wz`. Установщик не трогает файлы агента. Без прав администратора, без LLM внутри. [Что меняет установщик (англ.)](GUIDE.md#what-the-installer-changes)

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
