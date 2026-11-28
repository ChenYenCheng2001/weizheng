#!/usr/bin/env bash
# Context cost of one optimization loop through wz (bytes and ~tokens per call), for the
# matmul task: baseline -> candidate -> diff -> drill into hot functions.
#   validation/context.sh <wz> <wz-bench>   -> markdown table on stdout
set -euo pipefail
wz=$1 bench=$2
work=$(mktemp -d "${TMPDIR:-/tmp}/wz-ctx.XXXXXX")
trap 'rm -rf "$work"' EXIT
db=$work/wz.db

total_b=0 calls=0
call() {  # call <description> <wz args...>
  local desc=$1 sub=$2; shift 2
  local bytes
  bytes=$("$wz" "$sub" --db "$db" "$@" 2>&1 | wc -c)
  total_b=$((total_b + bytes)); calls=$((calls + 1))
  printf '| %s | wz %s | %d | ~%d |\n' "$desc" "$sub" "$bytes" $((bytes / 4))
}
echo "| step | call | bytes | tokens |"
echo "|---|---|---|---|"
call "baseline" collect --label naive -- "$bench" matmul n=512 variant=naive
call "candidate" collect --label transposed -- "$bench" matmul n=512 variant=transposed
call "compare" diff naive transposed
call "hot functions of the candidate" query transposed --node function --top 5
echo "| **total** | $calls calls | $total_b | ~$((total_b / 4)) |"
echo
echo "tokens ~ bytes/4. Each collect already contains the full shallow summary (no follow-up query needed)."
echo
echo '```'
"$wz" diff naive transposed --db "$db"
echo '```'
