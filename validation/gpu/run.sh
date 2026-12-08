#!/usr/bin/env bash
# What wz records for GPU programs with a known answer, against Nsight Systems and against no wz.
#   validation/gpu/run.sh WZ OUT     (Linux or WSL2, NVIDIA GPU, CUDA toolkit, nsys; wz built with the CUDA probe)
# Then: python3 validation/gpu/summary.py OUT
#   kernels and copies   each workload under wz --deep=cuda and under nsys, alternating, R times
#   other programs       the same workload alone and while another process holds the GPU, R times each
#   overhead             the program's own time (main to exit) without wz, under wz run --repeat 3, and with
#                        --deep=cuda; arms in rotating order, R2 times
set -uo pipefail
WZ=$(realpath "$1") OUT=$2 R=${R:-5} R2=${R2:-10}
HERE=$(cd "$(dirname "$0")" && pwd)
nsys_bin=$(find /opt/nvidia/nsight-systems -mindepth 2 -maxdepth 2 -name bin -type d 2>/dev/null | sort -V | tail -1)
export PATH=/usr/local/cuda/bin:${nsys_bin:-/nonexistent}:$PATH
for c in nvcc nsys python3; do command -v "$c" >/dev/null || { echo "missing: $c"; exit 2; }; done
mkdir -p "$OUT"
BIN=$OUT/gputest db=$OUT/wz.db
nvcc -O2 -o "$BIN" "$HERE/gputest.cu" || exit 1

# A slewed CLOCK_MONOTONIC (seen on WSL2 under systemd-timesyncd) moves every wall time but not CUPTI's.
python3 - <<'EOF' || { echo "CLOCK_MONOTONIC runs at another rate than CLOCK_MONOTONIC_RAW; fix the clock first"; exit 3; }
import time
m0, r0 = time.clock_gettime_ns(time.CLOCK_MONOTONIC), time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW)
time.sleep(2)
m1, r1 = time.clock_gettime_ns(time.CLOCK_MONOTONIC), time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW)
q = (m1 - m0) / (r1 - r0)
print(f"clock mono/raw {q:.5f}")
raise SystemExit(abs(q - 1) > 0.0005)
EOF
{
  echo "date $(date -u +%FT%TZ)"
  echo "wz $("$WZ" --version)"
  nvidia-smi --query-gpu=name,driver_version --format=csv,noheader
  nvcc --version | tail -1
  nsys --version
  uname -r
} >"$OUT/env.txt"

SQL="SELECT n.kind||'|'||n.name||'|'||m.metric_id||'|'||ifnull(m.value,'NULL')||'|'||m.status
     FROM metrics m JOIN nodes n ON n.id=m.node_id
     WHERE m.run_id=(SELECT max(id) FROM runs) AND (m.metric_id LIKE 'cuda.%' OR m.metric_id LIKE 'gpu.others.%')"
wz_deep() {  # wz_deep FILE ARGS...: the report, then the recorded values
  local f=$1; shift
  { "$WZ" run --db "$db" --deep=cuda -- "$BIN" "$@"; echo "== sql"; "$WZ" query --db "$db" --sql "$SQL"; } >"$f" 2>&1
}

conds=(
  "spin_10us   spin 10 2000"
  "spin_100us  spin 100 1000"
  "spin_1ms    spin 1000 200"
  "spin_10ms   spin 10000 50"
  "pinned_64   copy 64 20 pinned"
  "pageable_64 copy 64 20 pageable"
  "pageable_1  copy 1 200 pageable"
  "tiny_100k   tiny 100000"
)
for c in "${conds[@]}"; do
  read -r name args <<<"$c"
  d=$OUT/accuracy/$name
  mkdir -p "$d"
  for ((i = 1; i <= R; i++)); do
    # shellcheck disable=SC2086  # args are words
    wz_deep "$d/wz.$i.txt" $args
    # shellcheck disable=SC2086
    nsys profile -t cuda --force-overwrite true -o "$d/nsys.$i" "$BIN" $args >"$d/nsys.$i.txt" 2>&1
    for r in cuda_gpu_kern_sum cuda_gpu_mem_time_sum cuda_gpu_mem_size_sum; do
      echo "== $r"
      nsys stats -q --force-export true -r $r -f csv "$d/nsys.$i.nsys-rep" 2>&1
    done >>"$d/nsys.$i.txt"
    rm -f "$d/nsys.$i.sqlite" "$d/nsys.$i.nsys-rep"
  done
  echo "accuracy $name done"
done

d=$OUT/others
mkdir -p "$d"
# As agents run it: a cleared environment (no WSL_DISTRO_NAME, no CUDA_HOME).
wz_deep() {
  local f=$1; shift
  { env -i HOME="$HOME" PATH="$PATH" "$WZ" run --db "$db" --deep=cuda -- "$BIN" "$@"; echo "== sql"
    "$WZ" query --db "$db" --sql "$SQL"; } >"$f" 2>&1
}
for ((i = 1; i <= R; i++)); do
  wz_deep "$d/alone.$i.txt" spin 1000 200
  "$BIN" hold 8 >/dev/null 2>&1 &
  h=$!
  sleep 1
  wz_deep "$d/load.$i.txt" spin 1000 200
  wait $h
  wz_deep "$d/after.$i.txt" spin 1000 200  # the diff from the run under load says why it differs
done
echo "others done"

# With --repeat and no flag: kernels and copies from the untimed run for hot functions, in an agent's environment.
for ((i = 1; i <= R; i++)); do
  env -i HOME="$HOME" PATH="$PATH" "$WZ" run --db "$db" --repeat 3 -- "$BIN" copy 64 10 pinned >"$d/repeat.$i.txt" 2>&1
done

: >"$OUT/overhead.csv"
orders=("none wz deep" "wz deep none" "deep none wz")
for ((i = 1; i <= R2; i++)); do
  for w in "spin 1000 200" "tiny 20000" "copy 64 10 pinned"; do
    for a in ${orders[$((i % 3))]}; do
      tf=$OUT/timing.tmp
      : >"$tf"
      # shellcheck disable=SC2086
      case $a in
      none) for _ in 1 2 3; do GPU_TIMING=$tf "$BIN" $w >/dev/null 2>&1; done ;;
      wz) GPU_TIMING=$tf "$WZ" run --db "$db" --repeat 3 -- "$BIN" $w >/dev/null 2>&1 ;;
      deep) GPU_TIMING=$tf "$WZ" run --db "$db" --repeat 3 --deep=cuda -- "$BIN" $w >/dev/null 2>&1 ;;
      esac
      # the 3 timed repetitions; under wz a 4th run samples hot functions and is not timed
      head -3 "$tf" | awk -v w="${w// /_}" -v a="$a" -v i="$i" '{ print w "," a "," i "," $1 }' >>"$OUT/overhead.csv"
    done
  done
done
rm -f "$OUT/timing.tmp"
echo "overhead done"
echo GPU_VALIDATION_DONE
