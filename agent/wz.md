To measure a program, put `wz run --repeat 3 --` in front of the command you would run anyway, in any folder.
Measure once before the first change and again after each one. Build outside the measurement, in the same
shell command: BUILD && wz run --repeat 3 -- PROGRAM ARGS
It replaces `time`, repeat loops and output comparison: it prints time, memory, output and hot functions,
and what changed since the last run of the same command, including whether the output is identical.
Lines starting with `?` are unknowns, not zeros.
