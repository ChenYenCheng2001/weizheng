To measure a program, put `wz run --repeat 3 --` in front of the command you would run anyway, in any folder.
Measure once before the first change and again after each one. Build outside the measurement, in the same
shell command: BUILD && wz run --repeat 3 -- PROGRAM ARGS
Leave out `--repeat 3` for long commands and commands with side effects: it runs them three times.
It replaces `time`, repeat loops and output comparison: it prints time, memory, output and hot functions,
and what changed since the last run of the same command, including whether the output is identical.
Lines starting with `?` are unknowns, not zeros.
When you report to a person, say in plain words: what you found, how much of the whole it is, the numbers that
show it, what is measured and what is your guess, what was not observed, what to do next. Give time, memory and
output together; one better number is not a success. A share of CPU samples is not a share of the run time.
