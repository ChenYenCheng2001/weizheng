#!/usr/bin/env bash
# MCP stdio round trip: initialize, tools/list, a tool call, and error handling.
set -euo pipefail
wz=$1
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT

out=$(printf '%s\n' \
  '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"smoke","version":"0"}}}' \
  '{"jsonrpc":"2.0","method":"notifications/initialized"}' \
  '{"jsonrpc":"2.0","id":2,"method":"tools/list"}' \
  '{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"collect","arguments":{"command":["true"],"label":"smoke"}}}' \
  '{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"query","arguments":{"defs":"time"}}}' \
  '{"jsonrpc":"2.0","id":5,"method":"nope"}' \
  'not json' |
  "$wz" mcp --db "$dir/wz.db")

fail() { echo "FAIL: $*"; echo "$out"; exit 1; }
[[ $(wc -l <<<"$out") -eq 6 ]] || fail "expected 6 responses (notification gets none)"
grep -q '"id":1,.*"protocolVersion":"2025-06-18"' <<<"$out" || fail "initialize"
grep -q '"id":2,.*"name":"collect".*"name":"query".*"name":"diff"' <<<"$out" || fail "tools/list"
grep -q '"id":3,.*run 1 ok' <<<"$out" || fail "collect over MCP"
grep -q '"id":4,.*time.wall' <<<"$out" || fail "query defs"
grep '"id":5[,}]' <<<"$out" | grep -q -- '-32601' || fail "unknown method"
grep '"id":null' <<<"$out" | grep -q -- '-32700' || fail "parse error"
echo "mcp stdio ok"
