#!/usr/bin/env bash
# Same experiment as run.sh, for a Windows host where Claude Code runs on Windows and the task
# is built/run inside WSL. Every arm gets the same environment note: wzrun adds `wz run` in the shell,
# wz adds the MCP server, wzsub delegates measuring to the wz-measure subagent (wz always runs in WSL).
# Judged in WSL by check.sh. Run from Git Bash.
#   validation/agent/run_wsl.sh <task> <baseline|wzrun|wz|wzsub> <trials> <linux-path-to-wz> <results.csv> [model]
set -euo pipefail
task=$1 arm=$2 trials=$3 wz=$4 csv=$5 model=${6:-haiku}  # cheapest by default
here=$(cd "$(dirname "$0")" && pwd)
lin() {  # Git Bash path -> WSL path (D:/x/y -> /mnt/d/x/y)
  local m
  m=$(cygpath -m "$1")
  echo "/mnt/$(tr '[:upper:]' '[:lower:]' <<<"${m:0:1}")${m:2}"
}
here_lin=$(lin "$here")
header=task,arm,trial,pass,speedup,rss_ratio,input_tokens,cache_read,cache_write,output_tokens,tool_calls,wz_calls,turns,cost_usd,duration_s,api_requests
[[ -f $csv ]] || echo "$header" >"$csv"
[[ $(head -n 1 "$csv" | tr -d '\r') == "$header" ]] || { echo "$csv has other columns; use a new file"; exit 2; }
archive=${csv%.csv}.transcripts && mkdir -p "$archive"  # raw evidence behind every row

for trial in $(seq "$trials"); do
  ws=$(mktemp -d "${TMPDIR:-/tmp}/wz-agent-$task-$arm.XXXXXX")
  cp "$here/tasks/$task/"*.cpp "$ws/"
  ws_lin=$(lin "$ws")
  # Same Linux runner for every arm: exact argv into WSL in the task directory, no shell re-quoting.
  printf '#!/usr/bin/env bash\n# lx CMD [ARGS...]: run argv on Linux (WSL) in %s\nMSYS_NO_PATHCONV=1 exec wsl.exe -d Ubuntu --cd %q -e "$@"\n' \
    "$ws_lin" "$ws_lin" >"$ws/lx"
  chmod +x "$ws/lx"
  prompt="$(cat "$here/tasks/$task/prompt.md")

Environment: this machine runs Windows, but the program must be built and run on Linux. Edit the
files in the current directory. Run Linux commands with the ./lx wrapper, which passes its arguments
unchanged to Linux and runs them in this task's directory ($ws_lin), for example:
  ./lx g++ -O2 -o prog file.cpp && ./lx ./prog
Use ./lx bash -c '...' when you need pipes or loops on the Linux side."
  tools=(Bash Read Edit Write Glob Grep)
  if [[ $arm == wz ]]; then
    printf '{"mcpServers":{"wz":{"command":"wsl.exe","args":["-d","Ubuntu","--","%s","mcp","--db","%s/.wz/wz.db"]}}}' \
      "$wz" "$ws_lin" >"$ws/.mcp.json"
    tools+=(mcp__wz__collect mcp__wz__query mcp__wz__diff)
    prompt+="

An MCP server \`wz\` (tools collect, query, diff) is available for measuring programs. It runs inside
Linux: pass cwd \"$ws_lin\" and Linux-side commands, e.g. command [\"./prog\"]. One collect call can
run a build step (setup), measure the program, show its output, and diff against an earlier labeled
run (compare)."
  elif [[ $arm == wzrun ]]; then
    # wz in the shell the agent already uses: no MCP schemas to load, same request as the build or edit.
    echo '{"mcpServers":{}}' >"$ws/.mcp.json"
    # shellcheck disable=SC2016  # the wrapper's own $0/$@ must stay literal
    printf '#!/usr/bin/env bash\nexec "$(dirname "$0")/lx" %q "$@"\n' "$wz" >"$ws/wz" && chmod +x "$ws/wz"
    prompt+="

\`./wz run\` measures a program on Linux. Use it instead of \`time\`, repeat loops and output comparison. It
prints time, CPU, memory, output and hot functions; --compare adds the change against an earlier label
and whether stdout is identical. Build and measure in one shell command, e.g.:
  ./lx g++ -O2 -o prog file.cpp && ./wz run --label base --repeat 3 -- ./prog
  ./lx g++ -O2 -o prog file.cpp && ./wz run --label new --repeat 3 --compare base -- ./prog"
  elif [[ $arm == wzsub ]]; then
    # Measurement delegated to the Haiku wz-measure subagent, which uses `wz run` (no MCP, no nesting).
    echo '{"mcpServers":{}}' >"$ws/.mcp.json"
    mkdir -p "$ws/.claude/agents" && cp "$here/../../.claude/agents/wz-measure.md" "$ws/.claude/agents/"
    # shellcheck disable=SC2016  # the wrapper's own $0/$@ must stay literal
    printf '#!/usr/bin/env bash\nexec "$(dirname "$0")/lx" %q "$@"\n' "$wz" >"$ws/wz" && chmod +x "$ws/wz"
    tools+=(Agent)
    prompt+="

For every build, measure and compare step, delegate to the wz-measure subagent and tell it the exact
build and run commands. Here it runs wz as ./wz, e.g.:
  ./wz run --label base --setup 'g++ -O2 -o prog file.cpp' -- ./prog
  ./wz run --label new --setup 'g++ -O2 -o prog file.cpp' --compare base -- ./prog"
  else
    echo '{"mcpServers":{}}' >"$ws/.mcp.json"
  fi
  disallow=(WebFetch WebSearch "Bash(claude:*)")
  [[ $arm == wzsub ]] || disallow+=(Task Agent)
  start=$(date +%s)
  (cd "$ws" && env -u CLAUDECODE MSYS_NO_PATHCONV=1 timeout 1200 claude -p "$prompt" --model "$model" \
    --output-format stream-json --verbose --max-turns 50 --permission-mode acceptEdits \
    --strict-mcp-config --mcp-config "$(cygpath -m "$ws/.mcp.json")" --allowedTools "${tools[@]}" \
    --disallowedTools "${disallow[@]}" >"$ws/.transcript.jsonl" 2>"$ws/.stderr") || true
  dur=$(($(date +%s) - start))
  verdict=$(MSYS_NO_PATHCONV=1 wsl.exe -d Ubuntu -- bash "$here_lin/check.sh" "$task" "$ws_lin" "$wz" | tr -d '\r' || true)
  read -r pass speedup rss _ <<<"$verdict"
  read -r usage requests <<<"$(MSYS_NO_PATHCONV=1 wsl.exe -d Ubuntu -- python3 "$here_lin/transcript.py" "$ws_lin/.transcript.jsonl" | tr -d '\r')"
  cp "$ws/.transcript.jsonl" "$archive/$task-$arm-${ws##*.}.jsonl"
  echo "$task,$arm,$trial,$pass,$speedup,$rss,$usage,$dur,$requests" >>"$csv"
  echo "$task/$arm #$trial: $verdict | $usage | $requests requests | ${dur}s | $ws"
done
