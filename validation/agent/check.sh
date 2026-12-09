#!/usr/bin/env bash
# Judge a finished agent workspace with the same measurement for both arms.
#   check.sh <task> <workspace> <wz>   -> prints "pass|fail speedup rss_ratio" and exits 0/1
set -euo pipefail
task=$1 ws=$2 wz=$3
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

case $task in
matmul) src=mm.cpp need_speedup=3 max_rss=1.10 ;;
hotspot) src=scan.cpp need_speedup=5 max_rss=1000 ;;
pipeline) src="*.cpp" need_speedup=4 max_rss=1000 ;;
sqlparse | markdown | cjson | md4c | lexbor | lexbor3) "$REAL_PY" -I -B "$here/real.py" judge "$task" "$ws"; exit $? ;;
trap-*) "$REAL_PY" -I -B "$here/traps.py" judge "$task" "$ws"; exit $? ;;  # the VERDICT line of the final answer
*) echo "unknown task $task"; exit 2 ;;
esac

# $src is unquoted on purpose: it may be a glob (several files).
# shellcheck disable=SC2086
g++ -O2 -o "$tmp/orig" "$here/tasks/$task/"$src
# shellcheck disable=SC2086
g++ -O2 -o "$tmp/new" "$ws/"$src || { echo "fail build"; exit 1; }

measure() {  # median wall and peak RSS of 3 runs
  "$wz" collect --db "$tmp/j.db" --label "$1" --repeat 3 --only cpu,memory -- "$2" >/dev/null
  "$wz" query --db "$tmp/j.db" --sql "SELECT group_concat(m.value, ' ') FROM metrics m JOIN nodes n ON n.id=m.node_id
    WHERE m.run_id=(SELECT max(id) FROM runs) AND n.kind='run' AND m.metric_id IN ('time.wall','memory.rss.peak')
    ORDER BY m.metric_id" | sed -n 2p
}
read -r rss0 wall0 <<<"$(measure orig "$tmp/orig")"
read -r rss1 wall1 <<<"$(measure new "$tmp/new")"
out0=$("$tmp/orig") out1=$("$tmp/new")

same_output=0
if [[ $task == matmul ]]; then
  awk -v a="${out0#checksum }" -v b="${out1#checksum }" 'BEGIN { d = (a - b) / a; exit !(d < 1e-3 && d > -1e-3) }' && same_output=1
else
  [[ "$out0" == "$out1" ]] && same_output=1
fi
speedup=$(awk -v a="$wall0" -v b="$wall1" 'BEGIN { printf "%.2f", a / b }')
rss_ratio=$(awk -v a="$rss0" -v b="$rss1" 'BEGIN { printf "%.3f", b / a }')
if [[ $same_output == 1 ]] && awk -v s="$speedup" -v r="$rss_ratio" -v ns="$need_speedup" -v mr="$max_rss" \
  'BEGIN { exit !(s >= ns && r <= mr) }'; then
  echo "pass $speedup $rss_ratio"
else
  echo "fail $speedup $rss_ratio output_ok=$same_output"
  exit 1
fi
