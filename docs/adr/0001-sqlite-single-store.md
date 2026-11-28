# ADR 0001 — SQLite is the only store

**Status:** accepted

## Context
Agents lose information that only exists in their context window. Performance work needs history:
baselines, repetitions, before/after comparisons, and provenance for every number.

## Decision
- Every observation is persisted in one SQLite file (default `.wz/wz.db`, override with `--db` or `$WZ_DB`).
  The SQLite amalgamation is vendored (`third_party/sqlite`) and compiled in.
- Six tables: `runs`, `metric_defs`, `metrics`, `nodes`, `events`, `relations` (`schema/001_init.sql`).
  Migrations are embedded at build time and tracked with `PRAGMA user_version`.
- Explicit unknowns are a database constraint: `CHECK ((status = 'ok') = (value IS NOT NULL))`.
  A metric that could not be observed is stored with a status (`unknown`, `unsupported`, `denied`,
  `error`, `not_collected`) and a reason, never as `0`.
- Every metric references its `(id, version)` definition snapshot in `metric_defs`.
- WAL mode; one write transaction per run. Querying uses a read-only connection.

## Consequences
- Agents query instead of remembering; `query --sql` exposes the full model read-only.
- No ORM, graph engine or custom storage. Recursive CTEs over `relations` cover traversal.
- Events (time series, CUDA spans) are budgeted per run (`max_events`) and downsampled uniformly
  when over budget; the dropped count is recorded in `runs.conditions`.
