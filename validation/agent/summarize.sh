#!/usr/bin/env bash
# results.csv -> markdown: mean per (task, arm) and each arm's change against baseline per task.
# API requests are "-" for CSVs recorded before that column existed.
#   validation/agent/summarize.sh results.csv
set -euo pipefail
awk -F, '
function pctd(x, y) { return y ? sprintf("%+.0f%%", x / y * 100 - 100) : "-" }
NR > 1 {
  k = $1 "," $2; n[k]++; pass[k] += ($4 == "pass"); sp[k] += $5
  ctx[k] += $7 + $8 + $9; out[k] += $10
  tools[k] += $11; wzc[k] += $12; cost[k] += $14; dur[k] += $15; req[k] += $16
  tasks[$1] = 1
}
END {
  na = split("baseline wz wzrun wzsub", arms, " ")
  print "| task | arm | n | pass | speedup | API requests | tool calls (wz) | context tokens | output tokens | cost $ | wall s |"
  print "|---|---|---|---|---|---|---|---|---|---|---|"
  for (t in tasks) for (a = 1; a <= na; a++) {
    k = t "," arms[a]; if (!n[k]) continue
    printf "| %s | %s | %d | %d/%d | %.1fx | %s | %.1f (%.1f) | %.0f | %.0f | %.4f | %.0f |\n", t, arms[a], n[k], pass[k], n[k],
      sp[k] / n[k], req[k] ? sprintf("%.1f", req[k] / n[k]) : "-", tools[k] / n[k], wzc[k] / n[k], ctx[k] / n[k],
      out[k] / n[k], cost[k] / n[k], dur[k] / n[k]
  }
  print ""
  print "| task | arm vs baseline | API requests | tool calls | context tokens | output tokens | cost | wall time |"
  print "|---|---|---|---|---|---|---|---|"
  for (t in tasks) for (a = 2; a <= na; a++) {
    b = t ",baseline"; w = t "," arms[a]; if (!n[b] || !n[w]) continue
    printf "| %s | %s | %s | %s | %s | %s | %s | %s |\n", t, arms[a], pctd(req[w] / n[w], req[b] / n[b]),
      pctd(tools[w] / n[w], tools[b] / n[b]), pctd(ctx[w] / n[w], ctx[b] / n[b]), pctd(out[w] / n[w], out[b] / n[b]),
      pctd(cost[w] / n[w], cost[b] / n[b]), pctd(dur[w] / n[w], dur[b] / n[b])
  }
}' "$1"
