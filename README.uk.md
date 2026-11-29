# weizheng (`wz`)

**ШІ-агенти вгадують, що працює повільно. `wz` показує.** Одна команда перед будь-якою програмою: час, пам'ять, гарячі функції та що змінилося від попереднього запуску.

[English](README.md) · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · [Русский](README.ru.md) · Українська · [Español](README.es.md)

```console
$ wz run --repeat 3 -- ./scan      # до зміни
time         wall 904 ms ±2.96 ms · cpu 897 ms ±2.9 ms
hot          94% memcpy · 2% main · 2% memcmp

$ wz run --repeat 3 -- ./scan      # після зміни
better  time.wall 904 ms -> 12.9 ms (-98.6%) ±2.97 ms
same    memory.rss.peak 9.17 MiB -> 9.03 MiB (-1.55%) ±342 KiB
stdout: identical (63 B, sha256 a8d5449cfc7d)
```

## Встановлення для вас і вашого агента

Windows (PowerShell):

```powershell
irm https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.ps1 | iex
```

Linux (x86-64):

```bash
curl -fsSL https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.sh | bash
```

Перезапустіть агента. Тепер Claude Code вимірює за допомогою `wz` у кожному проєкті. Без налаштувань, без прав адміністратора, без LLM усередині. [Що змінює інсталятор (англ.)](GUIDE.md#what-the-installer-changes)

## Чи є користь?

Той самий агент (Claude Code, Haiku), ті самі завдання з оптимізації:

| | без `wz` | з `wz` | |
|---|---|---|---|
| Токени контексту, `matmul` | 169 892 | 73 994 | **−56%** |
| Токени контексту, `hotspot` | 117 497 | 83 103 | **−29%** |
| Запити до API, `matmul` | 8,2 | 4,2 | **−49%** |
| Запити до API, `hotspot` | 6,6 | 4,6 | **−30%** |

Середнє за 5 запусками, усюди p < 0,05. Окремий раунд дав таку саму картину, і кожне рішення пройшло незалежну перевірку. Два невеликі завдання, одна модель: [метод і обмеження (англ.)](BENCHMARKS.md).

- **Точно:** з кожним комітом перевіряється на програмах із відомою відповіддю.
- **Легко:** обчислення сповільнюється менш ніж на 1% (виміряно у Windows).
- **Чесно:** що не вдалося виміряти, позначено `?` із причиною, а не нулем.

Windows і Linux, із підтримкою GPU NVIDIA: [що записується (англ.)](GUIDE.md#what-it-records). [Apache 2.0](LICENSE) · [Посібник (англ.)](GUIDE.md) · [Бенчмарки (англ.)](BENCHMARKS.md)
