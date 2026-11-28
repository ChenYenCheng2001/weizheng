#!/usr/bin/env bash
# Observation overhead: target wall time bare vs under wz (shallow and each deep collector).
#   validation/overhead.sh <wz> <wz-bench> [reps=5]   -> markdown table on stdout
set -euo pipefail
wz=$1 bench=$2 reps=${3:-5}
work=$(mktemp -d "${TMPDIR:-/tmp}/wz-ovh.XXXXXX")
trap 'rm -rf "$work"' EXIT
db=$work/wz.db

median() { sort -g | awk '{ a[NR] = $1 } END { print (NR % 2) ? a[(NR + 1) / 2] : (a[NR / 2] + a[NR / 2 + 1]) / 2 }'; }
bare() {  # wall seconds of the workload alone
  for _ in $(seq "$reps"); do
    local t0 t1
    t0=$(date +%s%N); "$@" >/dev/null; t1=$(date +%s%N)
    awk -v a="$t0" -v b="$t1" 'BEGIN { printf "%.6f\n", (b - a) / 1e9 }'
  done | median
}
under() {  # time.wall recorded by wz for the same workload
  local opts=$1; shift
  for _ in $(seq "$reps"); do
    # shellcheck disable=SC2086
    "$wz" collect --db "$db" $opts -- "$@" >/dev/null
    "$wz" query --db "$db" --sql "SELECT m.value FROM metrics m JOIN nodes n ON n.id=m.node_id
      WHERE m.run_id=(SELECT max(id) FROM runs) AND n.kind='run' AND m.metric_id='time.wall'" | sed -n 2p
  done | median
}
row() {
  local name=$1 opts=$2; shift 2
  local b u
  b=$(bare "$@"); u=$(under "$opts" "$@")
  awk -v n="$name" -v o="${opts:-shallow}" -v b="$b" -v u="$u" \
    'BEGIN { printf "| %s | %s | %.3f | %.3f | %+.1f%% |\n", n, o, b, u, (u - b) / b * 100 }'
}

echo "| workload | collectors | bare (s) | under wz (s) | overhead |"
echo "|---|---|---|---|---|"
row "cpu 4 threads" "" "$bench" cpu threads=4 ms=1500
row "matmul blocked 768" "" "$bench" matmul n=768 variant=blocked
row "matmul blocked 768" "--deep=profile" "$bench" matmul n=768 variant=blocked
row "alloc 3M x 64 B" "" "$bench" alloc n=3000000 size=64
row "alloc 3M x 64 B" "--deep=alloc" "$bench" alloc n=3000000 size=64
row "mem 512 MiB" "" "$bench" mem mb=512 hold_ms=200
if "$bench" gpu mb=1 iters=1 hold_ms=0 >/dev/null 2>&1; then
  row "gpu saxpy 256 MiB x200" "" "$bench" gpu mb=256 iters=200 hold_ms=0
  row "gpu saxpy 256 MiB x200" "--deep=cuda" "$bench" gpu mb=256 iters=200 hold_ms=0
fi
echo
echo "median of $reps; bare = fork/exec/wait from bash, under wz = recorded time.wall (exec to exit)"
