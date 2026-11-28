#!/usr/bin/env bash
# Same experiment as run.sh, for a Windows host where Claude Code runs on Windows and the task
# is built/run inside WSL. Both arms get the same environment note; the wz arm adds only the MCP
# server (wz running inside WSL). Judged in WSL by check.sh. Run from Git Bash.
#   validation/agent/run_wsl.sh <task> <wz|baseline> <trials> <linux-path-to-wz> <results.csv> [model]
set -euo pipefail
task=$1 arm=$2 trials=$3 wz=$4 csv=$5 model=${6:-sonnet}
here=$(cd "$(dirname "$0")" && pwd)
lin() {  # Git Bash path -> WSL path (D:/x/y -> /mnt/d/x/y)
  local m
  m=$(cygpath -m "$1")
  echo "/mnt/$(tr '[:upper:]' '[:lower:]' <<<"${m:0:1}")${m:2}"
}
here_lin=$(lin "$here")
[[ -f $csv ]] || echo "task,arm,trial,pass,speedup,rss_ratio,input_tokens,cache_read,cache_write,output_tokens,tool_calls,wz_calls,turns,cost_usd,duration_s" >"$csv"

for trial in $(seq "$trials"); do
  ws=$(mktemp -d "${TMPDIR:-/tmp}/wz-agent-$task-$arm.XXXXXX")
  cp "$here/tasks/$task/"*.cpp "$ws/"
  ws_lin=$(lin "$ws")
  # Same Linux runner for both arms: exact argv into WSL in the task directory, no shell re-quoting.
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
  else
    echo '{"mcpServers":{}}' >"$ws/.mcp.json"
  fi
  start=$(date +%s)
  (cd "$ws" && env -u CLAUDECODE MSYS_NO_PATHCONV=1 claude -p "$prompt" --model "$model" \
    --output-format stream-json --verbose --max-turns 50 --permission-mode acceptEdits \
    --strict-mcp-config --mcp-config "$(cygpath -m "$ws/.mcp.json")" --allowedTools "${tools[@]}" \
    --disallowedTools WebFetch WebSearch Task >"$ws/.transcript.jsonl" 2>"$ws/.stderr") || true
  dur=$(($(date +%s) - start))
  verdict=$(MSYS_NO_PATHCONV=1 wsl.exe -d Ubuntu -- bash "$here_lin/check.sh" "$task" "$ws_lin" "$wz" | tr -d '\r' || true)
  read -r pass speedup rss _ <<<"$verdict"
  usage=$(MSYS_NO_PATHCONV=1 wsl.exe -d Ubuntu -- python3 "$here_lin/transcript.py" "$ws_lin/.transcript.jsonl" | tr -d '\r')
  echo "$task,$arm,$trial,$pass,$speedup,$rss,$usage,$dur" >>"$csv"
  echo "$task/$arm #$trial: $verdict | $usage | ${dur}s | $ws"
done
