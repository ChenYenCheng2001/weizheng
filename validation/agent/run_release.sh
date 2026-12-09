#!/usr/bin/env bash
# P4 controlled experiment with wz used exactly as released: the agent and the program run natively on this
# host, wz is an installed copy on PATH, and nothing else tells the agent about it.
#   baseline  no wz on PATH
#   wzrun     wz on PATH; the project's CLAUDE.md holds agent/wz.md, the text the installer gives the agent
#   wz        wz on PATH; the project's .mcp.json launches `wz mcp`, as GUIDE.md says
#   NAME=DIR  like wzrun, with the unpacked release archive DIR and the agent/wz.md in it (to compare versions)
# The prompt is the task alone, the same for every arm. Nothing personal reaches the agent: no user settings or
# plugins, no ~/.claude/CLAUDE.md or rules (an installed wz.md would reach the baseline), no auto memory, no CLAUDE_* variables of a parent session. Workspaces go in
# WORK_DIR, which Claude Code must already trust, or it will not read the project's CLAUDE.md.
# Arms are interleaved and their order rotates per trial. Costs real API usage; run deliberately.
# Stops at MAX_COST dollars (default 0.60) or when a run gets no reply. Runs already in the CSV are skipped, so the
# same command continues a round. The judge measures every arm with <install-prefix>.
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
settings="{\"claudeMdExcludes\":[\"$(native "$HOME/.claude/CLAUDE.md")\",\"$(native "$HOME/.claude")/rules/**\"]}"
header=task,arm,trial,pass,speedup,rss_ratio,input_tokens,cache_read,cache_write,output_tokens,tool_calls,wz_calls,turns,cost_usd,duration_s,api_requests
[[ -f $csv ]] || echo "$header" >"$csv"
[[ $(head -n 1 "$csv" | tr -d '\r') == "$header" ]] || { echo "$csv has other columns; use a new file"; exit 2; }
archive=${csv%.csv}.transcripts && mkdir -p "$archive"  # raw evidence behind every row

one() {  # task arm trial
  local task=$1 arm=${2%%=*} own=$prefix trial=$3 ws path start dur verdict pass speedup rss usage requests
  [[ $2 != *=* ]] || own=$(cd "${2#*=}" && pwd)
  ! grep -q "^$task,$arm,$trial," "$csv" || return 0
  local box=$WORK_DIR
  [[ -z ${DONE_DIR:-} ]] || box=$(mktemp -d "$WORK_DIR/box.XXXXXX")  # a parent folder of its own, as some agents write beside the workspace
  ws=$(mktemp -d "$box/wz-agent-$task-$arm.XXXXXX")
  case $task in
  sqlparse | markdown | cjson | md4c | lexbor | lexbor3) "$REAL_PY" -I -B "$here/real.py" setup "$task" "$(native "$ws")" ;;
  trap-*) "$REAL_PY" -I -B "$here/traps.py" setup "$task" "$(native "$ws")" ;;  # round 22: the project with a colleague's commit on top
  *) cp "$here/tasks/$task/"*.[ch]pp "$ws/" ;;
  esac
  git -C "$ws" init -q  # a project of its own, so that nothing is shared between runs
  mkdir "$ws/.tmp"      # and temporary files of its own (Git Bash keeps /tmp for all runs: outside.py counts who used it)
  if [[ -n ${DONE_DIR:-} ]]; then  # the start is committed, so that no agent has to look for the original elsewhere
    printf '%s\n' .tmp/ .mcp.json .transcript.jsonl .stderr .job CLAUDE.md .wz/ >>"$ws/.git/info/exclude"
    git -C "$ws" add -A 2>/dev/null
    git -C "$ws" rev-parse -q --verify HEAD >/dev/null ||  # a task that comes with its own history keeps it
      git -C "$ws" -c user.name=task -c user.email=task@localhost commit -qm start
  fi
  local tools=(Bash Read Edit Write Glob Grep)
  path=$PATH
  echo '{"mcpServers":{}}' >"$ws/.mcp.json"
  if [[ $arm != baseline ]]; then path=$own/bin:$PATH; fi
  if [[ -n ${REAL_PY:-} ]]; then path=$(cygpath -u "$(dirname "$REAL_PY")"):$path; fi  # a Python with pytest for the projects, the same in every arm
  if [[ $2 == *=* ]]; then cp "$own/agent/wz.md" "$ws/CLAUDE.md"; fi
  if [[ $arm == wzrun ]]; then cp "$here/../../agent/wz.md" "$ws/CLAUDE.md"; fi
  if [[ $arm == wz ]]; then
    echo '{"mcpServers":{"wz":{"command":"wz","args":["mcp"]}}}' >"$ws/.mcp.json"
    tools+=(mcp__wz__collect mcp__wz__query mcp__wz__diff)
  fi
  local shell=(LANG="${LANG:-}")
  if [[ -n ${GIT_ISO:-} ]]; then  # a copy of Git Bash that only agents use: without other programs of it running, its /tmp is the TMP of the run
    local part parts kept=
    IFS=: read -ra parts <<<"$path"
    for part in "${parts[@]}"; do case $part in /usr/* | /bin | /mingw64/* | "/c/Program Files/Git/"*) ;; *) kept+=:$part ;; esac; done
    path=$GIT_ISO/mingw64/bin:$GIT_ISO/usr/bin:$GIT_ISO/bin$kept
    shell=(CLAUDE_CODE_GIT_BASH_PATH="$(cygpath -w "$GIT_ISO/bin/bash.exe")")
  fi
  # on Windows a job object limits the memory of the whole tree and leaves nothing behind (jobrun.py)
  local runner=(timeout 1200)
  if command -v cygpath >/dev/null; then runner=("$py" -I -B "$(native "$here/jobrun.py")" "${MEM_MB:-4096}" 1200 "$(native "$ws/.job")" --); fi
  start=$(date +%s)
  (cd "$ws" && env "${clean[@]}" CLAUDE_CODE_DISABLE_AUTO_MEMORY=1 PATH="$path" \
    TMP="$(native "$ws/.tmp")" TEMP="$(native "$ws/.tmp")" TMPDIR="$(native "$ws/.tmp")" "${shell[@]}" \
    "${runner[@]}" claude -p "$(cat "$here/tasks/${task%%-*}/${PROMPT:-prompt}.md")" \
    --model "$model" --output-format stream-json --verbose --max-turns 50 --permission-mode acceptEdits \
    --setting-sources project --settings "$settings" --strict-mcp-config --mcp-config "$(native "$ws/.mcp.json")" \
    --allowedTools "${tools[@]}" --disallowedTools WebFetch WebSearch Task Agent "Bash(claude:*)" \
    >"$ws/.transcript.jsonl" 2>"$ws/.stderr" </dev/null) || true
  dur=$(($(date +%s) - start))
  if [[ -f $ws/.job ]]; then  # with the files the run changed in X:\tmp (the /tmp of Windows programs) or in WORK_DIR itself, and how many of them are older than the run
    local changed met=0 name
    changed=$({ find /d/tmp /c/tmp -mindepth 1 -newermt "@$start" 2>/dev/null | cut -d/ -f1-4
      find "$WORK_DIR" -mindepth 1 -maxdepth 1 -newermt "@$start" ! -path "$box" ! -path "${DONE_DIR:-none}" 2>/dev/null; } | sort -u)
    for name in $changed; do
      if (($(stat -c %W "$name") < start)); then
        met=$((met + 1))
      elif [[ -n ${DONE_DIR:-} && $name == /[cd]/tmp/* ]]; then  # what this run made there goes with it
        mkdir -p "$ws/.drive_tmp"
        mv "$name" "$ws/.drive_tmp/" || true
      fi
    done
    echo "$task,$arm,$trial,$(<"$ws/.job") drive_tmp $(wc -w <<<"$changed") drive_met $met" >>"${csv%.csv}.jobs"
  fi
  cp "$ws/.transcript.jsonl" "$archive/$task-$arm-${ws##*.}.jsonl"
  read -r usage requests <<<"$("$py" "$here/transcript.py" "$(native "$ws/.transcript.jsonl")" | tr -d '\r')"
  # A run cut off by the usage limit is not a result: no row, and the round stops here.
  if [[ ${requests:-0} == 0 ]] || grep -q '"usage_limit_reached"' "$ws/.transcript.jsonl"; then
    echo "$task/$arm #$trial: cut off (usage limit or login?), stopping; no row written"
    tail -c 300 "$ws/.transcript.jsonl" "$ws/.stderr"
    exit 3
  fi
  verdict=$(bash "$here/check.sh" "$task" "$ws" "$wz" 2>/dev/null | tr -d '\r' || true)
  read -r pass speedup rss _ <<<"$verdict"
  echo "$task,$arm,$trial,$pass,$speedup,$rss,$usage,$dur,$requests" >>"$csv"
  echo "$task/$arm #$trial: $verdict | $usage | $requests requests | ${dur}s | $ws"
  # DONE_DIR: a folder whose list nobody may read (icacls /deny USER:(RD)), so that no later run finds this one
  if [[ -n ${DONE_DIR:-} ]]; then mv "$box" "$DONE_DIR/" || { sleep 5; mv "$box" "$DONE_DIR/" || echo "$ws was not moved"; }; fi
}

for trial in $(seq "$trials"); do
  for task in ${TASKS:-matmul hotspot}; do
    for i in "${!arms[@]}"; do
      [[ ! -f $csv.stop ]] || { echo "stopped by $csv.stop"; exit 5; }
      one "$task" "${arms[(i + trial - 1) % ${#arms[@]}]}" "$trial"
      spent=$(awk -F, 'NR > 1 { s += $14 } END { printf "%.4f", s }' "$csv")
      if awk -v s="$spent" -v m="${MAX_COST:-0.60}" 'BEGIN { exit !(s > m) }'; then echo "cost cap reached: \$$spent"; exit 4; fi
    done
  done
done
echo "finished: \$$spent"
