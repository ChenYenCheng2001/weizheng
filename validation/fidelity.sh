#!/usr/bin/env bash
# Behavioral fidelity and blind-spot validation: run workloads with known ground truth
# under wz and check what was recorded. Exit 0 pass, 1 fail, 77 skip (capability absent;
# the skip itself is checked to be an explicit unknown with a reason, never a silent zero).
#   validation/fidelity.sh <case> <wz> <wz-bench>
set -euo pipefail
case_name=$1 wz=$2 bench=$3
work=$(mktemp -d "${TMPDIR:-/tmp}/wz-val.XXXXXX")
trap 'rm -rf "$work"' EXIT
db=$work/wz.db
MiB=1048576

q() { "$wz" query --db "$db" --sql "$1" | sed -n 2p; }
collect() { "$wz" collect --db "$db" "$@" >"$work/last.txt" || true; run=$(q "SELECT max(id) FROM runs"); }
# metric <id> [node-kind] [node-name-glob] -> "value status"
metric() {
  q "SELECT ifnull(m.value,'NULL')||' '||m.status||' '||m.reason FROM metrics m JOIN nodes n ON n.id=m.node_id
     WHERE m.run_id=$run AND m.metric_id='$1' AND n.kind='${2:-run}' AND n.name GLOB '${3:-*}' LIMIT 1"
}
fail() { echo "FAIL [$case_name]: $*"; cat "$work/last.txt"; exit 1; }
ok() { echo "ok   [$case_name] $*"; }
# range <label> <id> <lo> <hi> [node-kind] [name-glob]
range() {
  local r v st
  r=$(metric "$2" "${5:-run}" "${6:-*}")
  v=${r%% *}; st=$(cut -d' ' -f2 <<<"$r")
  [[ $st == ok ]] || fail "$1: $2 is '$r'"
  awk -v v="$v" -v lo="$3" -v hi="$4" 'BEGIN { exit !(v >= lo && v <= hi) }' || fail "$1: $2=$v not in [$3, $4]"
  ok "$1: $2=$v in [$3, $4]"
}
# explicit <id> : status must not be ok and must carry a reason
explicit() {
  local r st
  r=$(metric "$1" "${2:-run}")
  st=$(cut -d' ' -f2 <<<"$r")
  [[ $st != ok && $(cut -d' ' -f3- <<<"$r") != "" ]] || fail "$1 should be an explicit unknown, got '$r'"
  ok "$1 explicit: $r"
}
status_of() { metric "$1" "${2:-run}" | cut -d' ' -f2; }

case $case_name in
cpu)
  collect -- "$bench" cpu threads=2 ms=800 clock=cpu
  range "cpu time ~1.6 s" time.cpu 1.36 1.84
  read -r cpu_s _ <<<"$(metric time.cpu)"
  read -r wall_s wall_status _ <<<"$(metric time.wall)"
  read -r cores cores_status _ <<<"$(metric cpu.cores.mean)"
  [[ $wall_status == ok && $cores_status == ok ]] || fail "missing wall time or mean cores"
  # The host's CPU-time clock may run fast or slow vs wall time (VMs); wz calibrates and records it.
  ratio=$(q "SELECT ifnull(json_extract(env, '\$.cpu_clock_ratio'), 1) FROM runs WHERE id=$run")
  awk -v cpu="$cpu_s" -v wall="$wall_s" -v cores="$cores" -v ratio="$ratio" 'BEGIN {
    if (wall <= 0) exit 1
    delta = cores - cpu / wall
    exit !(delta >= -0.01 && delta <= 0.01 && cores > 0 && cores <= 2.02 * ratio)
  }' || fail "mean cores $cores does not match $cpu_s CPU seconds over $wall_s wall seconds (clock ratio $ratio)"
  ok "mean cores matches CPU time divided by wall time (host CPU clock ratio $ratio)"
  # A biased host must be flagged in the summary, not silently reported as normal.
  if awk -v r="$ratio" 'BEGIN { exit !(r > 1.02 || r < 0.98) }'; then
    "$wz" query --db "$db" last | grep -q '^! host CPU-time accounting runs' || fail "clock bias not flagged in summary"
    ok "host CPU-clock bias flagged in summary"
  fi
  ;;
mem)
  collect -- "$bench" mem mb=256 hold_ms=500
  range "exact peak" memory.rss.peak $((256 * MiB)) $((256 * MiB + 64 * MiB))
  range "sampled peak" memory.rss.sampled_max $((230 * MiB)) $((256 * MiB + 64 * MiB))
  ;;
io)
  [[ $(stat -f -c %T "$work") != tmpfs ]] || { echo "skip: tmpfs has no storage-layer writes"; exit 77; }
  collect -- "$bench" io mb=64 dir="$work"
  range "64 MiB written" io.write.bytes $((61 * MiB)) $((96 * MiB))
  range "write syscalls" io.write.syscalls 64 200
  ;;
spawn)
  collect -- "$bench" spawn children=4 ms=400 clock=cpu
  range "children CPU counted" time.cpu 1.36 1.9
  range "children observed" os.processes.observed 2 6
  n=$(q "SELECT count(*) FROM relations WHERE run_id=$run AND kind='child_of'")
  [[ $n -ge 2 ]] || fail "process tree: only $n child_of relations"
  ok "process tree traced: $n child_of relations"
  "$wz" query --db "$db" last --node process | grep -q 'wz-bench' || fail "--node process lists nothing"
  ok "--node process lists the tree"
  ;;
hot)
  collect --deep=profile -- "$bench" hot ms=1000
  st=$(status_of instruction.profile.samples)
  if [[ $st != ok ]]; then explicit instruction.profile.samples; exit 77; fi
  range "samples ~1 kHz" instruction.profile.samples 700 1300
  range "hot_a ~75%" instruction.profile.self_ratio 0.6 0.9 function '*hot_a*'
  range "hot_b ~25%" instruction.profile.self_ratio 0.12 0.35 function '*hot_b*'
  range "symbolized" instruction.profile.unresolved_ratio 0 0.1
  ;;
hot_short)  # ends before wz's first read of /proc/PID/maps (every 100 ms): the kernel's mapping records place it
  collect --deep=profile -- "$bench" hot ms=60
  st=$(status_of instruction.profile.samples)
  if [[ $st != ok ]]; then explicit instruction.profile.samples; exit 77; fi
  range "samples ~1 kHz" instruction.profile.samples 30 120
  range "hot_a ~75%" instruction.profile.self_ratio 0.5 0.95 function '*hot_a*'
  range "symbolized" instruction.profile.unresolved_ratio 0 0.1
  ;;
hot_fork)  # children that fork without exec and end within 100 ms run in their parent's mappings
  collect --deep=profile -- "$bench" spawn children=4 ms=60 clock=cpu
  st=$(status_of instruction.profile.samples)
  if [[ $st != ok ]]; then explicit instruction.profile.samples; exit 77; fi
  range "samples of 4 children ~1 kHz" instruction.profile.samples 150 330
  range "symbolized" instruction.profile.unresolved_ratio 0 0.1
  ;;
alloc)
  collect --deep=alloc -- "$bench" alloc n=100000 size=64 leak=10
  st=$(status_of memory.alloc.count)
  if [[ $st != ok ]]; then explicit memory.alloc.count; exit 77; fi
  range "malloc calls" memory.alloc.count 100000 110000
  range "frees" memory.alloc.frees 100000 110000
  range "leak >= 10 x 64 B" memory.alloc.leaked 640 1000000
  ;;
gpu)
  rc=0; "$bench" gpu mb=1 iters=1 hold_ms=0 >/dev/null 2>&1 || rc=$?
  if [[ $rc -eq 3 ]]; then
    collect -- true
    explicit gpu.memory.used.sampled_max   # no usable GPU: gpu.* must be explicit, not zero
    exit 77
  fi
  collect --deep=cuda -- "$bench" gpu mb=256 iters=100 hold_ms=600
  range "device memory +512 MiB" gpu.memory.used.delta_max $((400 * MiB)) $((800 * MiB)) device
  range "GPU busy seen" gpu.util.sampled_max 1 100 device
  if [[ $(status_of cuda.kernel.count) == ok ]]; then
    range "kernel launches" cuda.kernel.count 100 100
    range "memcpy bytes (2x256 MiB HtoD + 64 B DtoH)" cuda.memcpy.bytes $((512 * MiB)) $((512 * MiB + 4096))
    range "kernel node" cuda.kernel.count 100 100 kernel 'saxpy'
  else
    explicit cuda.kernel.count
  fi
  ;;
blindspots)
  # A process shorter than one interval: sampled metrics must say so, exact ones still hold.
  collect --interval 500 -- true
  explicit cpu.cores.sampled_max
  explicit memory.rss.sampled_max
  range "exact rusage still present" memory.rss.peak 1 $((64 * MiB))
  # Deep collectors that are off are reported as not collected, with the flag to enable them.
  [[ $(status_of memory.alloc.count) == not_collected ]] || fail "alloc should be not_collected"
  ok "deep collectors off are explicit"
  # An empty node listing must say why (here: profiling was excluded with --only).
  collect --only cpu -- true
  "$wz" query --db "$db" last --node function | grep -q '^no function nodes: not_collected' ||
    fail "empty --node listing without a reason"
  ok "empty node listing explains itself"
  # Database-level guarantee: no ok row without a value, no unknown without a reason.
  [[ $(q "SELECT count(*) FROM metrics WHERE (status='ok') <> (value IS NOT NULL) OR (status<>'ok' AND reason='')") == 0 ]] ||
    fail "silent unknowns in database"
  ok "no silent unknowns"
  # The summary must surface unknowns instead of hiding them.
  "$wz" query --db "$db" last | grep -q '^? ' || fail "summary hides unknowns"
  ok "summary lists unknowns"
  ;;
*)
  echo "unknown case $case_name"; exit 2 ;;
esac
