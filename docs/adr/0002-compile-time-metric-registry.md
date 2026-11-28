# ADR 0002 — Compile-time metric registry

**Status:** accepted

## Context
Metric meaning must not drift silently between versions: a diff of two runs is only valid if both
values mean the same thing.

## Decision
- All metrics are declared once in `src/metrics.hpp` as `constexpr MetricDef kMetrics[]`
  (id, parent, unit, source, scope, type, aggregation, better-direction, fidelity, version,
  capacity reference, limitations).
- A `static_assert` validates the registry at compile time: unique ids, known group/unit/scope,
  parent declared earlier in the same group, capacity reference exists with the same unit.
- On every read-write open, definitions are snapshotted into `metric_defs`. If a stored `(id, version)`
  differs from the compiled one, wz refuses to run: **changing a definition requires bumping its version.**
- Each collector declares the metric ids it owns; a unit test asserts every metric has exactly one owner,
  and `collect` turns any owned-but-unemitted metric into an explicit unknown.

## Consequences
- No external JSON registry, no runtime registration.
- `query --defs` and `query --trace` read definitions directly from the binary/DB.
