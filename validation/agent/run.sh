#!/usr/bin/env bash
# P4 controlled experiment: the same coding agent (Claude Code, headless) solves the same task
# with and without wz. Records tokens, API requests, tool calls, wall time, cost and success.
# wzrun adds `wz run` in the shell; wz adds the MCP server.
# Costs real API usage; run deliberately. (Windows host + WSL: see run_wsl.sh.)
#   validation/agent/run.sh <task: matmul|hotspot> <arm: baseline|wzrun|wz> <trials> <wz-binary> [results.csv] [model]
set -euo pipefail
task=$1 arm=$2 trials=$3 wz=$(realpath "$4") csv=${5:-results.csv} model=${6:-haiku}  # cheapest by default
here=$(cd "$(dirname "$0")" && pwd)
command -v claude >/dev/null || { echo "claude CLI (Claude Code) not found"; exit 2; }
header=task,arm,trial,pass,speedup,rss_ratio,input_tokens,cache_read,cache_write,output_tokens,tool_calls,wz_calls,turns,cost_usd,duration_s,api_requests
[[ -f $csv ]] || echo "$header" >"$csv"
[[ $(head -n 1 "$csv") == "$header" ]] || { echo "$csv has other columns; use a new file"; exit 2; }
archive=${csv%.csv}.transcripts && mkdir -p "$archive"  # raw evidence behind every row

for trial in $(seq "$trials"); do
  ws=$(mktemp -d "${TMPDIR:-/tmp}/wz-agent-$task-$arm.XXXXXX")
  cp "$here/tasks/$task/"*.cpp "$ws/"
  prompt=$(cat "$here/tasks/$task/prompt.md")
  tools=(Bash Read Edit Write Glob Grep)
  if [[ $arm == wz ]]; then
    printf '{"mcpServers":{"wz":{"command":"%s","args":["mcp","--db","%s/.wz/wz.db"]}}}' "$wz" "$ws" >"$ws/.mcp.json"
    tools+=(mcp__wz__collect mcp__wz__query mcp__wz__diff)
    prompt+=$'\n\nAn MCP server `wz` (tools collect, query, diff) is available for measuring programs. One collect\ncall can run a build step (setup), measure the program, show its output, and diff against an earlier\nlabeled run (compare).'
  else
    echo '{"mcpServers":{}}' >"$ws/.mcp.json"
  fi
  if [[ $arm == wzrun ]]; then
    ln -s "$wz" "$ws/wz"
    prompt+="

\`./wz run\` measures a program. Use it instead of \`time\`, repeat loops and output comparison. It
prints time, CPU, memory, output and hot functions; --compare adds the change against an earlier label
and whether stdout is identical. Build and measure in one shell command, e.g.:
  g++ -O2 -o prog file.cpp && ./wz run --label base --repeat 3 -- ./prog
  g++ -O2 -o prog file.cpp && ./wz run --label new --repeat 3 --compare base -- ./prog"
  fi
  start=$(date +%s)
  (cd "$ws" && env -u CLAUDECODE claude -p "$prompt" --model "$model" --output-format stream-json --verbose \
    --max-turns 50 --permission-mode acceptEdits --strict-mcp-config --mcp-config "$ws/.mcp.json" \
    --allowedTools "${tools[@]}" --disallowedTools WebFetch WebSearch Task \
    >"$ws/.transcript.jsonl" 2>"$ws/.stderr") || true
  dur=$(($(date +%s) - start))
  verdict=$(bash "$here/check.sh" "$task" "$ws" "$wz" || true)
  read -r pass speedup rss _ <<<"$verdict"
  read -r usage requests <<<"$(python3 "$here/transcript.py" "$ws/.transcript.jsonl")"
  cp "$ws/.transcript.jsonl" "$archive/$task-$arm-${ws##*.}.jsonl"
  echo "$task,$arm,$trial,$pass,$speedup,$rss,$usage,$dur,$requests" >>"$csv"
  echo "$task/$arm #$trial: $verdict | $usage | $requests requests | ${dur}s | $ws"
done
