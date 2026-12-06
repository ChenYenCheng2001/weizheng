To measure a program, put `hyperfine -N` in front of the command you would run anyway, in any folder.
Measure once before the first change and again after each one. Build outside the measurement, in the same
shell command: BUILD && hyperfine -N 'PROGRAM ARGS'
It runs the command at least 10 times. Use `--runs 1` for long commands and commands with side effects.
It replaces `time` and repeat loops: it prints the mean time, its standard deviation, the range and the number of runs.
It does not measure memory, compare output or show where the time goes: use other tools for those.
A difference within the standard deviations is noise.
That is one input: where the result must stay correct, run others yourself.
When you report to a person, say in plain words: what you found, how much of the whole it is, the numbers that
show it, what is measured and what is your guess, what was not observed, what to do next. Give time, memory and
output together; one better number is not a success.
