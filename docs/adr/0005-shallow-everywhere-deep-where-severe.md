# ADR 0005 — Shallow everywhere, deep only where severe

**Status:** accepted

## Context
Agents pay for every token and tool call. A full report wastes context; a narrow one hides the real
bottleneck.

## Decision
- `collect` returns the summary view directly (no extra call): one line per resource group with only its
  depth-1 metrics, then the **most severe** group expanded to all depths and its top detail nodes.
- Severity of a metric = value / capacity (`capacity_ref`, e.g. GPU memory used / total) or, for duration
  counters outside `time`, value / `time.wall`. Group severity is the maximum. No root-cause inference.
- Unknowns are always listed (`? ids status: reason`), compressed to `group.*` when a whole group shares
  a reason. Deep collectors that were off are listed with the flag that enables them.
- Everything else is one targeted call away: `query --metric/--node/--trace/--events/--sql`, `diff`.

## Consequences
- Text is the default output (compact); `--json`/`format=json` gives the same data structured.
- The severity heuristic only ranks; interpretation stays with the agent.
