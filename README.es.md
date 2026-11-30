# weizheng (`wz`)

**Los agentes de programación adivinan qué va lento. `wz` se lo muestra.** Un comando delante de cualquier programa: tiempo, memoria, funciones calientes y qué cambió desde la última ejecución.

[English](README.md) · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · [Русский](README.ru.md) · [Українська](README.uk.md) · Español

```console
$ wz run --repeat auto -- ./scan   # antes del cambio
time         wall 965 ms ±28 ms · cpu 957 ms ±28.9 ms
hot          94% memcpy · 3% [ntdll.dll] (no symbol) · 2% NtAllocateVirtualMemory

$ wz run --repeat auto -- ./scan   # después
better  time.wall 961 ms -> 14.2 ms (-98.5%) p=0.000 n=10+10
~       memory.rss.peak 8.98 MiB -> 9.06 MiB (+0.957%) p=0.002 n=10+10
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

Reinicia el terminal y el agente, y dile al agente:

> Ejecuta `wz --rules` y guarda lo que imprime, palabra por palabra, en tus instrucciones para todos los proyectos.

Desde entonces mide con `wz`. El instalador no toca los archivos de tu agente. Sin permisos de administrador y sin LLM dentro. [Qué cambia el instalador (en inglés)](GUIDE.md#what-the-installer-changes)

## ¿Sirve de algo?

El mismo agente (Claude Code, Haiku) en las mismas tareas de optimización:

| | sin `wz` | con `wz` | |
|---|---|---|---|
| Tokens de contexto, `matmul` | 143 327 | 74 001 | **−48%** |
| Tokens de contexto, `hotspot` | 146 609 | 71 951 | **−51%** |
| Peticiones a la API, `matmul` | 7,1 | 4,2 | **−42%** |
| Peticiones a la API, `hotspot` | 8,0 | 4,0 | **−50%** |
| Tiempo total, `matmul` | 123 s | 37 s | **−70%** |
| Tiempo total, `hotspot` | 46 s | 19 s | **−60%** |

Parte de ese tiempo es **comprobar menos**: sin `wz`, los agentes probaron otras entradas en 6 de 6 ejecuciones de `hotspot`; con él, en 0 de 6. Todos los programas terminados fueron correctos con entradas que nadie pidió. Todavía [no se ha comparado](BENCHMARKS.md) con un agente con otras herramientas y las mismas reglas.

Media de 6 ejecuciones (7 en `matmul` sin `wz`), v0.3.0. El plan se fijó antes de la primera ejecución y cada diferencia tiene p < 0,05 tras la corrección de Holm. Un límite de uso la detuvo en 25 de 80 ejecuciones; todas las que terminaron pasaron una comprobación independiente. Las aceleraciones logradas no difieren significativamente, pero `matmul` alcanzó 11,0× con `wz` y 15,7× sin él (p = 0,35), así que parte del tiempo ahorrado puede ser optimización no hecha. Una ronda anterior coincidió en tokens y peticiones. Dos tareas pequeñas, un solo modelo, un solo equipo: [método y límites (en inglés)](BENCHMARKS.md).

- **Preciso:** se comprueba en cada commit con programas de respuesta conocida.
- **Sobrecarga en Windows:** menos de un 1% en un cálculo que usa poca memoria; en uno limitado por la memoria, el muestreo cambió el tiempo hasta un +15% y un −29% ([detalles](BENCHMARKS.md#overhead)). `--only cpu,memory` no muestrea.
- **Honesto:** lo que no pudo medir se marca con `?` y el motivo, nunca como cero.

Windows y Linux, con GPU NVIDIA: [qué registra (en inglés)](GUIDE.md#what-it-records). [Apache 2.0](LICENSE) · [Guía (en inglés)](GUIDE.md) · [Pruebas (en inglés)](BENCHMARKS.md)
