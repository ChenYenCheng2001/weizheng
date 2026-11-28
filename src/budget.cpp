#include "budget.hpp"

#include <algorithm>
#include <cstdio>

namespace wz {

Budget Budget::cli() { return Budget{}; }

Budget Budget::mcp() {
  Budget b;
  b.max_seconds = 600;
  b.max_repeat = 10;
  b.min_interval_ms = 20;
  b.max_output_bytes = 12'000;
  b.max_rows = 200;
  b.max_sql_ms = 2'000;
  b.max_events = 20'000;
  b.max_tail_bytes = 2048;
  b.max_nodes_per_kind = 50;
  b.no_new_privs = true;
  return b;
}

double clamp_noted(double requested, double lo, double hi, const char* what, std::vector<std::string>& notes) {
  double v = std::max(requested, lo);
  if (hi > 0) v = std::min(v, hi);
  if (v != requested) {
    char buf[160];
    std::snprintf(buf, sizeof buf, "%s clamped %g -> %g by budget", what, requested, v);
    notes.emplace_back(buf);
  }
  return v;
}

std::string fit_output(std::string text, std::size_t max_bytes) {
  if (max_bytes == 0 || text.size() <= max_bytes) return text;
  const std::size_t total = text.size();
  std::size_t cut = text.rfind('\n', max_bytes - std::min<std::size_t>(max_bytes, 120));
  if (cut == std::string::npos) cut = max_bytes / 2;
  text.resize(cut);
  text += "\n... truncated " + std::to_string(total - cut) + " bytes by output budget; narrow the query\n";
  return text;
}

}  // namespace wz
