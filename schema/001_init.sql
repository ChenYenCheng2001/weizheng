-- weizheng schema v1 (PRAGMA user_version = 1).
-- Six core tables. Events are timestamped relative to runs.mono_start_ns.

CREATE TABLE runs (
  id              INTEGER PRIMARY KEY,
  label           TEXT,
  command         TEXT NOT NULL,              -- JSON array (argv)
  cwd             TEXT NOT NULL,
  status          TEXT NOT NULL,              -- running|ok|failed|timeout|interrupted|error
  exit_code       INTEGER,
  term_signal     INTEGER,
  started_at_ns   INTEGER NOT NULL,           -- CLOCK_REALTIME at t=0
  ended_at_ns     INTEGER,
  mono_start_ns   INTEGER NOT NULL,           -- CLOCK_MONOTONIC at t=0
  clock_offset_ns INTEGER NOT NULL,           -- REALTIME - MONOTONIC (calibrated)
  clock_error_ns  INTEGER NOT NULL,           -- calibration uncertainty
  wz_version      TEXT NOT NULL,
  env             TEXT NOT NULL DEFAULT '{}', -- JSON: host, kernel, cpu, gpu, driver
  conditions      TEXT NOT NULL DEFAULT '{}', -- JSON: collectors, interval, budget, repeat
  stdout_tail     TEXT,
  stderr_tail     TEXT
);
CREATE INDEX runs_by_label ON runs(label, id);

CREATE TABLE metric_defs (
  id           TEXT NOT NULL,
  version      INTEGER NOT NULL,
  parent       TEXT NOT NULL,
  unit         TEXT NOT NULL,
  source       TEXT NOT NULL,
  scope        TEXT NOT NULL,
  type         TEXT NOT NULL,
  agg          TEXT NOT NULL,
  direction    TEXT NOT NULL,
  fidelity     TEXT NOT NULL,
  capacity_ref TEXT NOT NULL DEFAULT '',
  limitations  TEXT NOT NULL DEFAULT '',
  PRIMARY KEY (id, version)
) WITHOUT ROWID;

CREATE TABLE nodes (
  id     INTEGER PRIMARY KEY,
  run_id INTEGER NOT NULL REFERENCES runs(id) ON DELETE CASCADE,
  kind   TEXT NOT NULL,                       -- run|process|device|function|dso|kernel|memcpy|alloc_bucket
  key    TEXT NOT NULL,                       -- identity within the run
  name   TEXT NOT NULL,
  attrs  TEXT NOT NULL DEFAULT '{}',
  UNIQUE (run_id, kind, key)
);

CREATE TABLE metrics (
  run_id      INTEGER NOT NULL REFERENCES runs(id) ON DELETE CASCADE,
  node_id     INTEGER NOT NULL REFERENCES nodes(id) ON DELETE CASCADE,
  metric_id   TEXT NOT NULL,
  def_version INTEGER NOT NULL,
  value       REAL,
  status      TEXT NOT NULL
              CHECK (status IN ('ok','unknown','unsupported','denied','error','not_collected')),
  reason      TEXT NOT NULL DEFAULT '',
  samples     INTEGER NOT NULL DEFAULT 1,     -- observations aggregated (or repetitions)
  error       REAL,                           -- uncertainty, same unit as value
  t_ns        INTEGER,                        -- observation time (relative)
  PRIMARY KEY (run_id, node_id, metric_id),
  FOREIGN KEY (metric_id, def_version) REFERENCES metric_defs(id, version),
  CHECK ((status = 'ok') = (value IS NOT NULL))  -- explicit unknowns: no silent zeros
) WITHOUT ROWID;
CREATE INDEX metrics_by_metric ON metrics(metric_id, run_id);

CREATE TABLE events (
  id      INTEGER PRIMARY KEY,
  run_id  INTEGER NOT NULL REFERENCES runs(id) ON DELETE CASCADE,
  node_id INTEGER NOT NULL REFERENCES nodes(id) ON DELETE CASCADE,
  kind    TEXT NOT NULL,                      -- sample|span|mark
  name    TEXT NOT NULL,
  t_ns    INTEGER NOT NULL,
  dur_ns  INTEGER,
  value   REAL,
  attrs   TEXT
);
CREATE INDEX events_by_name ON events(run_id, name, t_ns);

CREATE TABLE relations (
  run_id   INTEGER NOT NULL REFERENCES runs(id) ON DELETE CASCADE,
  src      INTEGER NOT NULL REFERENCES nodes(id) ON DELETE CASCADE,
  dst      INTEGER NOT NULL REFERENCES nodes(id) ON DELETE CASCADE,
  kind     TEXT NOT NULL,                     -- child_of|part_of|on_device
  evidence TEXT NOT NULL DEFAULT '',
  PRIMARY KEY (src, kind, dst)
) WITHOUT ROWID;
CREATE INDEX relations_by_dst ON relations(dst);
