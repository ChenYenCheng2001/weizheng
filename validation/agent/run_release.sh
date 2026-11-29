#!/usr/bin/env bash
# P4 controlled experiment with wz used exactly as released: the agent and the program run natively on this
# host, wz is an installed copy on PATH, and nothing but the README tells the agent about it.
#   baseline  no wz on PATH
#   wzrun     wz on PATH; the project's CLAUDE.md holds the README's agent snippet with the task's commands
#   wz        wz on PATH; the project's .mcp.json launches `wz mcp`, as the README says
# The prompt is the task alone, the same for every arm. Nothing personal reaches the agent: no user settings or
# plugins, no ~/.claude/CLAUDE.md, no auto memory, no CLAUDE_* variables of a parent session. Workspaces go in
# WORK_DIR, which Claude Code must already trust, or it will not read the project's CLAUDE.md.
# Arms are interleaved and their order rotates per trial. Costs real API usage; run deliberately.
# Stops at MAX_COST dollars (default 0.60) or when a run gets no reply.
#   WORK_DIR=DIR validation/agent/run_release.sh <install-prefix> <results.csv> <trials> [model] [arm...]
set -euo pipefail
prefix=$(cd "$1" && pwd) csv=$2 trials=$3 model=${4:-haiku}
shift $(($# < 4 ? $# : 4))
arms=("$@") && [[ ${#arms[@]} -gt 0 ]] || arms=(baseline wzrun wz)
here=$(cd "$(dirname "$0")" && pwd)
wz=$prefix/bin/wz
"$wz" --version
! command -v wz >/dev/null || { echo "wz is already on PATH: the baseline arm would see it"; exit 2; }
py=$(command -v python3 || command -v python)
native() { if command -v cygpath >/dev/null; then cygpath -m "$1"; else echo "$1"; fi; }
mkdir -p "${WORK_DIR:?set WORK_DIR to a folder Claude Code trusts}"
clean=(-u CLAUDECODE)
while IFS='=' read -r k _; do
  case $k in CLAUDE_CODE_OAUTH_TOKEN) ;; CLAUDE*) clean+=(-u "$k") ;; esac
done < <(env)
settings="{\"claudeMdExcludes\":[\"$(native "$HOME/.claude/CLAUDE.md")\"]}"
header=task,arm,trial,pass,speedup,rss_ratio,input_tokens,cache_read,cache_write,output_tokens,tool_calls,wz_calls,turns,cost_usd,duration_s,api_requests
[[ -f $csv ]] || echo "$header" >"$csv"
[[ $(head -n 1 "$csv" | tr -d '\r') == "$header" ]] || { echo "$csv has other columns; use a new file"; exit 2; }
archive=${csv%.csv}.transcripts && mkdir -p "$archive"  # raw evidence behind every row

snippet() {  # the README's agent block, with "your own build and run commands"
  awk '/^```text/ { on = 1; next } /^```/ { if (on) exit } on' "$here/../../README.md" |
    sed "s|make app|$1|; s|\./app --input sample\.json|$2|"
}

one() {  # task arm trial
  local task=$1 arm=$2 trial=$3 src bin ws path start dur verdict pass speedup rss usage requests
  case $task in matmul) src=mm.cpp bin=mm ;; hotspot) src=scan.cpp bin=scan ;; esac
  ws=$(mktemp -d "$WORK_DIR/wz-agent-$task-$arm.XXXXXX")
  cp "$here/tasks/$task/"*.cpp "$ws/"
  local tools=(Bash Read Edit Write Glob Grep)
  path=$PATH
  echo '{"mcpServers":{}}' >"$ws/.mcp.json"
  if [[ $arm != baseline ]]; then path=$prefix/bin:$PATH; fi
  if [[ $arm == wzrun ]]; then snippet "g++ -O2 -o $bin $src" "./$bin" >"$ws/CLAUDE.md"; fi
  if [[ $arm == wz ]]; then
    echo '{"mcpServers":{"wz":{"command":"wz","args":["mcp"]}}}' >"$ws/.mcp.json"
    tools+=(mcp__wz__collect mcp__wz__query mcp__wz__diff)
  fi
  start=$(date +%s)
  (cd "$ws" && env "${clean[@]}" CLAUDE_CODE_DISABLE_AUTO_MEMORY=1 PATH="$path" \
    timeout 1200 claude -p "$(cat "$here/tasks/$task/prompt.md")" \
    --model "$model" --output-format stream-json --verbose --max-turns 50 --permission-mode acceptEdits \
    --setting-sources project --settings "$settings" --strict-mcp-config --mcp-config "$(native "$ws/.mcp.json")" \
    --allowedTools "${tools[@]}" --disallowedTools WebFetch WebSearch Task Agent "Bash(claude:*)" \
    >"$ws/.transcript.jsonl" 2>"$ws/.stderr" </dev/null) || true
  dur=$(($(date +%s) - start))
  cp "$ws/.transcript.jsonl" "$archive/$task-$arm-${ws##*.}.jsonl"
  read -r usage requests <<<"$("$py" "$here/transcript.py" "$(native "$ws/.transcript.jsonl")" | tr -d '\r')"
  if [[ ${requests:-0} == 0 ]]; then
    echo "$task/$arm #$trial: no reply (usage limit or login?), stopping"
    tail -c 300 "$ws/.transcript.jsonl" "$ws/.stderr"
    exit 3
  fi
  verdict=$(bash "$here/check.sh" "$task" "$ws" "$wz" 2>/dev/null | tr -d '\r' || true)
  read -r pass speedup rss _ <<<"$verdict"
  echo "$task,$arm,$trial,$pass,$speedup,$rss,$usage,$dur,$requests" >>"$csv"
  echo "$task/$arm #$trial: $verdict | $usage | $requests requests | ${dur}s | $ws"
}

for trial in $(seq "$trials"); do
  for task in matmul hotspot; do
    for i in "${!arms[@]}"; do
      one "$task" "${arms[(i + trial - 1) % ${#arms[@]}]}" "$trial"
      spent=$(awk -F, 'NR > 1 { s += $14 } END { printf "%.4f", s }' "$csv")
      if awk -v s="$spent" -v m="${MAX_COST:-0.60}" 'BEGIN { exit !(s > m) }'; then echo "cost cap reached: \$$spent"; exit 4; fi
    done
  done
done
echo "finished: \$$spent"
