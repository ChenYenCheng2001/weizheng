#pragma once
// The three core operations. CLI and MCP both call exactly these.

#include <atomic>
#include <cstdint>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <vector>

#include "budget.hpp"
#include "db.hpp"

namespace wz {

using json = nlohmann::json;

extern std::atomic<bool> g_interrupted;  // set by SIGINT/SIGTERM handlers

template <class T>
json opt_json(const std::optional<T>& v) {
  return v ? json(*v) : json(nullptr);
}

struct CollectArgs {
  std::vector<std::string> command;
  std::string cwd, label;
  double timeout_s = 0;              // per repetition, 0 = budget default
  int interval_ms = 100;
  int repeat = 1;                    // 0 = auto: as many as the decision needs (stats.hpp)
  std::vector<std::string> deep;     // deep collectors to enable ("all" = every one)
  std::vector<std::string> only;     // restrict shallow collectors (empty = all)
  std::string compare;               // run selector, or "same" = last run of this command: also return the diff
  std::vector<std::string> setup;    // argv run once before measuring (e.g. a build); not observed
  bool tee = false;                  // pass the output of the first repetition on to wz's own stdout and stderr
  std::string ignore_output;         // regex: text that does not count when outputs are compared
  std::vector<std::string> results;  // files the program writes, compared as its output
  double rtol = 0, atol = 0;         // JSON result files: numbers this close count as equal
  std::vector<std::string> skip;     // set by collect: collectors that a repetition leaves out
};

struct QueryArgs {
  std::string run;                   // selector; empty = list runs
  std::string metric;                // id prefix
  std::string node;                  // node kind
  std::string sort;                  // metric used to rank nodes
  int top = 10;
  std::string trace;                 // metric id
  std::string events;                // event/series name
  std::string sql;                   // read-only SQL
  std::optional<std::string> defs;   // registry listing by prefix
  bool output = false;               // captured stdout/stderr tails
  int limit = 10;                    // runs listing
};

struct DiffArgs {
  std::string a, b;
  double threshold = 0.05;           // relative change considered significant
  std::string node;                  // compare nodes of this kind instead of run/device metrics
  int top = 10;
  bool all = false;                  // include unchanged metrics
  double rtol = 0, atol = 0;         // result files: numbers this close count as equal
};

json collect(Db& db, const CollectArgs& args, const Budget& budget);
json query(const Db& db, const QueryArgs& args, const Budget& budget);
json query_defs(const std::string& prefix);
json diff(const Db& db, const DiffArgs& args, const Budget& budget);

std::string render_collect(const json& j);
std::string render_collect_brief(const json& j);  // `wz run`
std::string render_query(const json& j);
std::string render_diff(const json& j);

// Shared formatting / loading helpers.
std::string fmt_value(double v, std::string_view unit);
std::string fmt_num(double v);

struct MetricRow {
  std::string metric, node_kind, node_key, node_name;
  std::optional<double> value, error;
  std::string status, reason;
  int64_t samples = 0;
};
std::vector<MetricRow> load_metrics(const Db& db, int64_t run, std::string_view prefix = {});
// Device-wide GPU readings include other processes: they describe the target only if it uses the GPU itself.
bool target_uses_gpu(const std::vector<MetricRow>& rows);
// Processes outside the target that had the GPU during a run (gpu.others.*): their names, or "" if none were seen.
std::string other_gpu_processes(const Db& db, int64_t run);
std::string render_change(const json& change);  // one diff line
// Values of each repetition, for the metrics that decide. Empty for runs recorded before 0.4.
using Samples = std::map<std::string, std::vector<double>>;
Samples load_samples(const Db& db, int64_t run);
json run_header(const Db& db, int64_t run);

}  // namespace wz
