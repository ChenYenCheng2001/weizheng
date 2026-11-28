#!/usr/bin/env bash
# results.csv -> markdown: mean per (task, arm) and the wz/baseline ratio per task.
#   validation/agent/summarize.sh results.csv
set -euo pipefail
awk -F, 'NR > 1 {
  k = $1 "," $2; n[k]++; pass[k] += ($4 == "pass"); sp[k] += $5
  tok[k] += $7 + $8 + $9 + $10; ctx[k] += $7 + $8 + $9; out[k] += $10
  tools[k] += $11; wzc[k] += $12; turns[k] += $13; cost[k] += $14; dur[k] += $15
  tasks[$1] = 1
}
END {
  print "| task | arm | n | pass | speedup | tool calls (wz) | turns | context tokens | output tokens | cost $ | wall s |"
  print "|---|---|---|---|---|---|---|---|---|---|---|"
  for (t in tasks) for (a = 0; a < 2; a++) {
    arm = a ? "wz" : "baseline"; k = t "," arm; if (!n[k]) continue
    printf "| %s | %s | %d | %d/%d | %.1fx | %.1f (%.1f) | %.1f | %.0f | %.0f | %.3f | %.0f |\n", t, arm, n[k], pass[k], n[k],
      sp[k] / n[k], tools[k] / n[k], wzc[k] / n[k], turns[k] / n[k], ctx[k] / n[k], out[k] / n[k], cost[k] / n[k], dur[k] / n[k]
  }
  print ""
  print "| task | tool calls | turns | context tokens | output tokens | cost | wall time |"
  print "|---|---|---|---|---|---|---|"
  for (t in tasks) {
    b = t ",baseline"; w = t ",wz"; if (!n[b] || !n[w]) continue
    printf "| %s | %+.0f%% | %+.0f%% | %+.0f%% | %+.0f%% | %+.0f%% | %+.0f%% |\n", t,
      (tools[w] / n[w]) / (tools[b] / n[b]) * 100 - 100, (turns[w] / n[w]) / (turns[b] / n[b]) * 100 - 100,
      (ctx[w] / n[w]) / (ctx[b] / n[b]) * 100 - 100, (out[w] / n[w]) / (out[b] / n[b]) * 100 - 100,
      (cost[w] / n[w]) / (cost[b] / n[b]) * 100 - 100, (dur[w] / n[w]) / (dur[b] / n[b]) * 100 - 100
  }
}' "$1"
