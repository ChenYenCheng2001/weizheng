To measure a program, put `hyperfine -N --runs 3` in front of the command you would run anyway, in any folder.
Measure once before the first change and again after each one. Build outside the measurement, in the same
shell command: BUILD && hyperfine -N --runs 3 'PROGRAM ARGS'
It runs the command 3 times. Use `--runs 1` for commands with side effects and `--runs 10` for commands under 0.1 s.
It replaces `time` and repeat loops: it prints the mean time, its standard deviation and the range.
It does not show where the time goes and does not compare output: save the output before and after and use `cmp`.
On Windows it does not measure memory. Run this once per version, it prints the peak in MiB:
powershell -NoProfile -Command '$p=Start-Process ./PROGRAM.exe -NoNewWindow -PassThru; $m=0; while(!$p.HasExited){$p.Refresh(); $m=[Math]::Max($m,$p.PeakWorkingSet64)}; $m/1MB'
A difference within the standard deviations is noise.
That is one input: where the result must stay correct, run others yourself.
When you report to a person, say in plain words: what you found, how much of the whole it is, the numbers that
show it, what is measured and what is your guess, what was not observed, what to do next. Give time, memory and
output together; one better number is not a success.
