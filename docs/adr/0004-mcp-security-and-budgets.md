# ADR 0004 — MCP security model and budgets

**Status:** accepted

## Context
An agent calling `collect` executes programs. wz must never widen what the agent could already do,
and every call must have bounded cost in time and context.

## Decision
- wz never elevates privileges. Targets started over MCP run with `PR_SET_NO_NEW_PRIVS`, so setuid
  helpers (`sudo`, `su`, ...) cannot gain privileges — enforced by the kernel, not by string matching.
- Commands are executed as argv (`execvpe`), never through a shell implicitly. stdin is `/dev/null`;
  stdout/stderr are captured to files and only bounded tails are stored.
- Fixed MCP budget (`Budget::mcp()`): timeout ≤ 600 s per repetition, ≤ 10 repetitions, interval ≥ 20 ms,
  ≤ 12 kB per tool response (whole lines, with a truncation note), ≤ 200 rows, SQL ≤ 2 s,
  ≤ 20 000 stored events, ≤ 50 nodes per kind. Clamping is reported back as a note.
- `query --sql`: separate read-only connection, `PRAGMA query_only`, a single statement,
  `sqlite3_stmt_readonly` check, authorizer denying `ATTACH`/`DETACH` and all but metadata pragmas,
  progress-handler deadline.
- Timeout/interruption: SIGTERM to the target's process group, SIGKILL after 2 s; the run is still recorded.

## Consequences
- CLI and MCP share the same core functions; only the budget differs.
- Unit tests assert `NoNewPrivs: 1` in MCP-started targets, budget clamping, and SQL write/ATTACH refusal.
