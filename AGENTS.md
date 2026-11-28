# AGENTS.md

Two audiences: agents **using** wz to optimize code, and agents **developing** wz.

## Using wz

1. `collect` the baseline with a label. Read the summary it returns; do not re-query it.
2. Change one thing. `collect` again with a new label.
3. `diff <baseline> <candidate>`. The verdict is `improvement`, `regression`, `trade-off` or
   `no significant change`. Use `repeat` (3–5) when changes are small; diff then accounts for noise.
4. The summary names the hottest functions (`hot` line). Go deeper only where it matters: `deep=alloc` (heap),
   `deep=cuda` (kernels/memcpy), then `query node=function|kernel|alloc_bucket`.
5. `? metric status: reason` lines are explicit unknowns. Never treat them as zero; read the reason.
6. Use `query trace=<metric>` before trusting a number you will act on (fidelity, limitations, error).

Run selectors: `3`, `last`, `last~1`, `baseline`, `baseline~1`.

## Developing wz

Read [CLAUDE.md](CLAUDE.md) first: its principles are binding.

- Build/test: `cmake --preset ci && cmake --build --preset ci && ctest --preset ci` (Linux only).
- Layout: `src/` core (collect/query/diff/db/target/budget/clock, cli, mcp/), `src/collectors/`
  (one file per domain, no DB access), `src/probes/` (built independently, injected into targets),
  `schema/` (migrations), `tests/`, `benchmarks/` (`wz-bench` ground-truth workloads), `validation/`.
- Adding a metric: declare it in `src/metrics.hpp` (the `static_assert` validates it), emit it from
  exactly one collector listed in that collector's `metrics()`, and add a ground-truth check in
  `validation/fidelity.sh`. Changing an existing definition requires bumping its `version`.
- A collector must emit a value **or** `missing(status, reason)` for every metric it owns.
- No new abstraction without a concrete need. CLI and MCP must keep calling the same core functions.
- Every MCP-reachable operation must stay inside `Budget::mcp()`.
