# weizheng (`wz`)

**Los agentes de programación adivinan qué va lento. `wz` se lo muestra.** Un comando delante de cualquier programa: tiempo, memoria, funciones calientes y qué cambió desde la última ejecución.

[English](README.md) · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · [Русский](README.ru.md) · [Українська](README.uk.md) · Español

```console
$ wz run --repeat 3 -- ./scan      # antes del cambio
time         wall 904 ms ±2.96 ms · cpu 897 ms ±2.9 ms
hot          94% memcpy · 2% main · 2% memcmp

$ wz run --repeat 3 -- ./scan      # después
better  time.wall 904 ms -> 12.9 ms (-98.6%) ±2.97 ms
same    memory.rss.peak 9.17 MiB -> 9.03 MiB (-1.55%) ±342 KiB
stdout: identical (63 B, sha256 a8d5449cfc7d)
```

## Instalación, para ti y tu agente

Windows (PowerShell):

```powershell
irm https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.ps1 | iex
```

Linux (x86-64):

```bash
curl -fsSL https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.sh | bash
```

Reinicia el agente. Claude Code ya mide con `wz` en todos los proyectos. Sin configuración, sin permisos de administrador y sin LLM dentro. [Qué cambia el instalador (en inglés)](GUIDE.md#what-the-installer-changes)

## ¿Sirve de algo?

El mismo agente (Claude Code, Haiku) en las mismas tareas de optimización:

| | sin `wz` | con `wz` | |
|---|---|---|---|
| Tokens de contexto, `matmul` | 169 892 | 73 994 | **−56%** |
| Tokens de contexto, `hotspot` | 117 497 | 83 103 | **−29%** |
| Peticiones a la API, `matmul` | 8,2 | 4,2 | **−49%** |
| Peticiones a la API, `hotspot` | 6,6 | 4,6 | **−30%** |

Media de 5 ejecuciones, todas con p < 0,05. Otra ronda dio el mismo resultado y todas las soluciones pasaron una comprobación independiente. Dos tareas pequeñas, un solo modelo: [método y límites (en inglés)](BENCHMARKS.md).

- **Preciso:** se comprueba en cada commit con programas de respuesta conocida.
- **Ligero:** un cálculo tarda menos de un 1% más (medido en Windows).
- **Honesto:** lo que no pudo medir se marca con `?` y el motivo, nunca como cero.

Windows y Linux, con GPU NVIDIA: [qué registra (en inglés)](GUIDE.md#what-it-records). [Apache 2.0](LICENSE) · [Guía (en inglés)](GUIDE.md) · [Pruebas (en inglés)](BENCHMARKS.md)
