# weizheng (`wz`)

**Un espejo de rendimiento para agentes de programación.** Un comando delante de cualquier programa: tiempo, memoria, funciones calientes y qué cambió desde la última ejecución.

[English](README.md) · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · [Русский](README.ru.md) · [Українська](README.uk.md) · Español

```console
$ wz run --repeat auto -- ./scan   # antes del cambio
time         wall 965 ms ±28 ms · cpu 957 ms ±28.9 ms
hot          94% memcpy · 3% [ntdll.dll] (no symbol) · 2% NtAllocateVirtualMemory

$ wz run --repeat auto -- ./scan   # después
better  time.wall 961 ms -> 14.2 ms (-98.5%) p<0.001 n=10+10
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

**En proyectos reales no se muestra ahorro.** En la [ronda 17 (en inglés)](BENCHMARKS.md), planificada antes de la primera ejecución, Claude Code (Haiku) recibió solo el objetivo, sin la orden de medir, en código lento de tres proyectos de código abierto (sqlparse, Python-Markdown, lexbor), 144 ejecuciones. Con `wz` usó un 5% menos de contexto que sin reglas y sin `wz` (intervalo del 95%: de −20% a +11%, p = 0,57); por proyecto, +3%, +21% y −31%. Todas las ejecuciones, con `wz` o sin él, pasaron una comprobación independiente, lograron casi la misma aceleración y midieron el tiempo antes del primer cambio: el agente mide aunque no se le pida. Hallado después: en los dos proyectos de Python, `wz` y la utilidad de memoria de los agentes con hyperfine solo midieron el lanzador de Python, así que la memoria que estos agentes informaron ahí es errónea (corregido en v0.4.0, más abajo).

**Tampoco cuando `wz` nombra funciones de Python.** En la [ronda 20 (en inglés)](BENCHMARKS.md), planificada antes de la primera ejecución, en los mismos dos proyectos de Python y solo con el objetivo, 160 ejecuciones, la versión v0.4.0 nombraba la función del arreglo de upstream. Los agentes con `wz` ejecutaron un perfilador propio antes del primer cambio en 14 de 80 ejecuciones, sin `wz` en 80 de 80; contexto −4,2% (intervalo del 95%: de −11,7% a +3,8%, p = 0,33). Todas las ejecuciones pasaron la comprobación.

En dos tareas pequeñas de un solo archivo, cuyo texto ordena medir, sí lo hay:

| | sin `wz` | con `wz` | |
|---|---|---|---|
| Tokens de contexto, `matmul` | 171 842 | 83 135 | **−52%** |
| Tokens de contexto, `hotspot` | 135 443 | 85 121 | **−37%** |
| Peticiones a la API, `matmul` | 8,2 | 4,6 | **−44%** |
| Peticiones a la API, `hotspot` | 7,5 | 4,7 | **−38%** |
| Tiempo total, `matmul` | 107 s | 49 s | **−54%** |
| Tiempo total, `hotspot` | 45 s | 28 s | **−39%** |

**En una tarea mayor (7 archivos, 220 líneas) no se muestra ahorro.** En la [ronda 15 (en inglés)](BENCHMARKS.md), 20 ejecuciones por brazo, los agentes con `wz` usaron un 14% menos de contexto, un 15% menos de peticiones y un 12% menos de tiempo que sin reglas; frente a hyperfine con reglas a medida, un 13% y un 10% menos, y un 5% más de tiempo. Ninguna de las seis diferencias se sostiene tras la corrección.

**Mucho de esto probablemente no es propio de `wz`.** Un agente con hyperfine, una pequeña utilidad de memoria y reglas hechas para ellos necesitó casi lo mismo ([ronda 14, en inglés](BENCHMARKS.md), 20 ejecuciones por brazo): con `wz` el contexto y las peticiones fueron un 12–14% menores, no se aprecia diferencia de tiempo y ninguna de las seis diferencias se sostiene tras la corrección. Gran parte del ahorro parece venir de decirle al agente cómo medir; `wz` lo trae en una sola instalación, con memoria, funciones calientes y comparación de salidas incluidas.

Parte de ese tiempo es **comprobar menos**: sin `wz`, los agentes probaron otras entradas en 17 de 20 ejecuciones de `hotspot`; con él, en 5 de 20. Todos los programas terminados fueron correctos con entradas que nadie pidió.

Media de 20 ejecuciones, v0.4.0, Windows. «Sin `wz`» significa sin reglas, con hyperfine instalado. El plan se fijó antes de la primera ejecución, cada diferencia de la tabla tiene p < 0,05 tras la corrección de Holm (el tiempo de `hotspot` se apoya en parte en dos ejecuciones largas) y todas las ejecuciones pasaron una comprobación independiente. `matmul` llegó a 11,0× sin `wz` y 9,0× con él (p = 0,15); en las rondas 9–12, 11× o más apareció en 13 de 47 ejecuciones sin `wz` y en 6 de 66 con él (post hoc, p = 0,012), así que parte del tiempo ahorrado puede ser optimización no hecha. **Una repetición con la versión siguiente** ([ronda 18, en inglés](BENCHMARKS.md), 20 ejecuciones por brazo): contexto −37% y −46%, peticiones −38% y −39%, tiempo de `matmul` −53%, todo se sostiene; el tiempo de `hotspot`, −17%, no se sostiene, así que esa fila no se muestra repetible. Después, antes de la siguiente ejecución, la regla se cambió en público: el tiempo se prueba con las dos tareas juntas; con ella, la [ronda 19 (en inglés)](BENCHMARKS.md) (20 ejecuciones por brazo, la versión publicada como v0.4.0) la cumplió: contexto −34% y −43%, peticiones −35% y −37%, tiempo conjunto −40%, todas las ejecuciones aprobadas. Dos tareas pequeñas, un solo modelo, un solo equipo: [método y límites (en inglés)](BENCHMARKS.md).

- **Preciso:** se comprueba en cada commit con programas de respuesta conocida; lo de GPU, en una máquina con GPU, que la CI no tiene ([cifras](BENCHMARKS.md#measurement-accuracy)). **Corregido en v0.4.0:** en Windows, el Python de Microsoft Store lanzado por otro programa (un venv, `sh -c`, `py`) se ejecutaba fuera de lo que observa `wz`, así que el tiempo de CPU, la memoria y las funciones calientes eran los del lanzador, sin `?` (hallado en la ronda 17, [detalles (en inglés)](BENCHMARKS.md)). Ahora esos procesos se encuentran y se cuentan, y una nota los nombra; uno que termina en unos 20 ms aún puede perderse sin nota. **Corregido en v0.5.0:** en Linux, un programa más pequeño que el propio `wz` (unos 22 MiB con la biblioteca de NVIDIA cargada) recibía la memoria máxima de `wz` (`true`: 21,7 MiB, ahora 1,1 MiB), sin `?` ([detalles (en inglés)](BENCHMARKS.md#measurement-accuracy)).
- **Sobrecarga**, frente a no usar `wz`, 60 ejecuciones emparejadas en Windows: las ejecuciones cronometradas de `--repeat` no se muestrean, de +0,1% a +0,2% en un bucle nativo y de +0,2% a +2% en uno de Python; una ejecución única se muestrea mientras se cronometra, de +1,1% a +1,3% y de +2% a +3%. En uno limitado por la memoria, el muestreo cambió el tiempo hasta un +15% y un −29% ([detalles](BENCHMARKS.md#overhead)). `--only cpu,memory` no muestrea. En Linux (WSL2), 60 ejecuciones emparejadas: una ejecución única +0,6% en el bucle nativo y +1,7% en el de Python; sin muestreo, 0,0% y +0,9% (dentro del ruido).
- **Honesto:** lo que no pudo medir se marca con `?` y el motivo, nunca como cero, salvo los procesos efímeros que se acaban de nombrar.

Windows y Linux, con GPU NVIDIA: [qué registra (en inglés)](GUIDE.md#what-it-records). [Apache 2.0](LICENSE) · [Guía (en inglés)](GUIDE.md) · [Pruebas (en inglés)](BENCHMARKS.md)
