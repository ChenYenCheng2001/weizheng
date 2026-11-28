#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace wz {

// Every operation runs under a budget. CLI budgets are generous; MCP budgets are hard caps
// so an agent cannot run unbounded work or flood its own context.
struct Budget {
  double max_seconds = 0;           // per repetition; 0 = unlimited
  int max_repeat = 100;
  int min_interval_ms = 10;
  std::size_t max_output_bytes = 0; // 0 = unlimited
  int max_rows = 1000;              // query rows (sql, nodes, events)
  int max_sql_ms = 10'000;
  std::size_t max_events = 50'000;  // stored per run
  std::size_t max_tail_bytes = 4096;
  std::size_t max_nodes_per_kind = 100;
  bool no_new_privs = false;        // PR_SET_NO_NEW_PRIVS on the target

  static Budget cli();
  static Budget mcp();
};

// Clamp a requested value into [lo, hi] (hi <= 0 means unbounded), noting any change.
double clamp_noted(double requested, double lo, double hi, const char* what, std::vector<std::string>& notes);

// Cut text to the output budget, keeping whole lines and telling the reader what was dropped.
std::string fit_output(std::string text, std::size_t max_bytes);

}  // namespace wz
