#!/usr/bin/env bash
# wz run: brief report, exit code passes through, setup + compare in one call.
set -euo pipefail
wz=$1
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cd "$dir"
fail() { echo "FAIL: $*"; printf '%s\n' "$out"; exit 1; }

out=$("$wz" run --label base --setup "touch built" -- sh -c 'test -f built && echo result 42' 2>&1) || fail "base run"
grep -q '^run 1 ok' <<<"$out" || fail "header"
grep -q '^stdout .*: result 42' <<<"$out" || fail "stdout line"
grep -q '^time ' <<<"$out" || fail "time line"
[[ $(wc -l <<<"$out") -le 12 ]] || fail "brief output too long"

out=$("$wz" run --label cand --compare base -- sh -c 'echo result 42' 2>&1) || fail "compare run"
grep -q '^verdict: ' <<<"$out" || fail "verdict"
grep -q '^stdout: identical' <<<"$out" || fail "stdout identical"
grep -qE '^(few|~|better|worse) +time\.wall ' <<<"$out" || fail "time.wall missing from the comparison"
grep -qE '^(few|~|better|worse) +memory\.rss\.peak ' <<<"$out" || fail "memory.rss.peak missing from the comparison"

out=$("$wz" run --setup "echo 'two words' > made && test -f made" -- cat made 2>&1) || fail "setup with shell syntax"
grep -q '^stdout .*: two words' <<<"$out" || fail "setup shell output"

# Zero configuration: the same command again compares with its last run; any folder of the project shares the runs.
out=$("$wz" run -- sh -c 'echo same' 2>&1) || fail "first run"
! grep -q '^verdict: ' <<<"$out" || fail "nothing to compare with yet"
out=$("$wz" run -- sh -c 'echo same' 2>&1) || fail "second run"
grep -q '^verdict: ' <<<"$out" || fail "no automatic comparison"
out=$("$wz" run --repeat auto -- sh -c 'echo auto' 2>&1) || fail "repeat auto"
grep -qE '^run [0-9]+ ok .* x10( |$)' <<<"$out" || fail "the first automatic run takes 10 repetitions"
out=$("$wz" run --repeat auto -- sh -c 'echo auto' 2>&1) || fail "repeat auto again"
grep -qE '^(~|better|worse) +time\.wall .* p(=[01]\.[0-9]+|<0\.001) n=' <<<"$out" || fail "p and n of the comparison"
mkdir -p .git sub/deep
out=$(cd sub/deep && "$wz" run --compare base -- sh -c 'echo result 42' 2>&1) || fail "run in a subfolder"
grep -q '^stdout: identical' <<<"$out" || fail "label from another folder"
[[ ! -e sub/deep/.wz ]] || fail "second database in a subfolder"
[[ $(cat .wz/.gitignore) == '*' ]] || fail "the database must ignore itself in git"

# --tee: the program's output is the caller's, unchanged and once; the report goes to stderr.
got=$("$wz" run --tee --repeat 2 -- sh -c 'echo one; sleep 0.2; echo two; echo oops >&2' 2>report)
out=$(cat report)
[[ $got == $'one\ntwo' ]] || fail "tee: stdout is '$got'"
[[ $(grep -c '^oops$' report) -eq 1 ]] || fail "tee: stderr"
grep -q '^time ' report || fail "tee: report on stderr"
out=$("$wz" run --tee -- sh -c 'echo first; sleep 0.2; seq 100000' 2>/dev/null | head -n 1) || true
[[ $out == first ]] || fail "tee into a pipe that closes"

out=$("$wz" --rules)
grep -q 'wz run --repeat auto --' <<<"$out" || fail "rules"

rc=0
out=$("$wz" run -- sh -c 'exit 3' 2>&1) || rc=$?
[[ $rc -eq 3 ]] || fail "exit code $rc, want 3"
echo "wz run ok"
