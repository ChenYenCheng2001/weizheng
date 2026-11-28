-- weizheng schema v2: full-output evidence. The stored tails are truncated; a digest of the whole
-- stdout/stderr lets diff state "identical" or "differs" without re-running the program.
ALTER TABLE runs ADD COLUMN stdout_bytes INTEGER;
ALTER TABLE runs ADD COLUMN stdout_sha256 TEXT;
ALTER TABLE runs ADD COLUMN stderr_bytes INTEGER;
ALTER TABLE runs ADD COLUMN stderr_sha256 TEXT;
