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
grep -qE '^(same|better|worse) +time\.wall ' <<<"$out" || fail "time.wall missing from the comparison"
grep -qE '^(same|better|worse) +memory\.rss\.peak ' <<<"$out" || fail "memory.rss.peak missing from the comparison"

out=$("$wz" run --setup "echo 'two words' > made && test -f made" -- cat made 2>&1) || fail "setup with shell syntax"
grep -q '^stdout .*: two words' <<<"$out" || fail "setup shell output"

rc=0
out=$("$wz" run -- sh -c 'exit 3' 2>&1) || rc=$?
[[ $rc -eq 3 ]] || fail "exit code $rc, want 3"
echo "wz run ok"
