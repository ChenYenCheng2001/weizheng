To measure a program, put `wz run --repeat auto --` in front of the command you would run anyway, in any folder.
Measure once before the first change and again after each one. Build outside the measurement, in the same
shell command: BUILD && wz run --repeat auto -- PROGRAM ARGS
It runs the command up to 11 times. Leave out `--repeat auto` for long commands and commands with side effects.
It replaces `time`, repeat loops and output comparison: it prints time, memory, output and hot functions,
and what changed since the last run of the same command, including whether the output is identical.
To check several inputs in the same call, put them in one command, which is compared as a whole:
wz run --repeat auto -- sh -c 'PROGRAM INPUT1; PROGRAM INPUT2'
`~` means no difference beyond noise. Lines starting with `?` are unknowns, not zeros.
When you report to a person, say in plain words: what you found, how much of the whole it is, the numbers that
show it, what is measured and what is your guess, what was not observed, what to do next. Give time, memory and
output together; one better number is not a success. A share of CPU samples is not a share of the run time.
