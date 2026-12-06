// MCP tools: thin argument mapping onto the same collect/query/diff the CLI uses,
// always under the MCP budget (hard caps, output limit, no privilege gain for targets).

#include <memory>
#include <stdexcept>

#include "../ops.hpp"

namespace wz {
namespace {

json schema(json props, std::vector<std::string> required = {}) {
  json s = {{"type", "object"}, {"properties", std::move(props)}, {"additionalProperties", false}};
  if (!required.empty()) s["required"] = required;
  return s;
}

const json kFormat = {{"type", "string"}, {"enum", {"text", "json"}}, {"description", "default text (compact)"}};

template <class T>
T arg(const json& a, const char* key, T def) {
  if (!a.contains(key) || a[key].is_null()) return def;
  try {
    return a[key].get<T>();
  } catch (const json::exception&) {
    throw std::invalid_argument(std::string("argument '") + key + "' has the wrong type");
  }
}

json text_result(std::string text, bool is_error = false) {
  return {{"content", json::array({{{"type", "text"}, {"text", std::move(text)}}})}, {"isError", is_error}};
}

}  // namespace

json mcp_tool_list() {
  return json::array(
      {{{"name", "collect"},
        {"description",
         "Run a command under native observation (time, CPU, memory, GPU, I/O, PMU, ...) and store it as a run. "
         "Returns every resource shallowly with the most used one expanded; unknowns are explicit."},
        {"inputSchema",
         schema({{"command", {{"type", "array"}, {"items", {{"type", "string"}}}, {"minItems", 1},
                              {"description", "argv, executed without a shell; use [\"sh\",\"-c\",\"...\"] if needed"}}},
                 {"label", {{"type", "string"}, {"description", "name to query/diff later (e.g. 'baseline')"}}},
                 {"setup", {{"type", "array"}, {"items", {{"type", "string"}}},
                            {"description", "argv run once before measuring and not measured, e.g. "
                                            "[\"g++\",\"-O2\",\"-o\",\"prog\",\"prog.cpp\"]; on failure its output "
                                            "is returned and nothing is measured"}}},
                 {"compare", {{"type", "string"},
                              {"description", "run to diff against in the same call (e.g. 'baseline'); "
                                              "includes whether stdout is byte-identical"}}},
                 {"ignore_output", {{"type", "string"},
                                    {"description", "regex; matching text does not count when outputs are compared"}}},
                 {"result", {{"type", "array"}, {"items", {{"type", "string"}}},
                             {"description", "files the command writes, compared between runs; JSON by value"}}},
                 {"rtol", {{"type", "number"}, {"minimum", 0}}},
                 {"atol", {{"type", "number"}, {"minimum", 0}}},
                 {"cwd", {{"type", "string"}}},
                 {"repeat", {{"type", "integer"}, {"minimum", 0}, {"maximum", 10}, {"description", "timed repetitions, plus one for hot functions; 0 = automatic, up to 10"}}},
                 {"timeout_s", {{"type", "number"}, {"description", "per repetition, max 600"}}},
                 {"interval_ms", {{"type", "integer"}, {"minimum", 20}, {"description", "sampling interval, default 100"}}},
                 {"deep", {{"type", "array"}, {"items", {{"type", "string"}, {"enum", {"alloc", "cuda", "all"}}}},
                           {"description", "deeper collectors: alloc=heap probe, cuda=kernels/memcpy (hot functions are always profiled)"}}},
                 {"only", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "restrict shallow collectors"}}},
                 {"format", kFormat}},
                {"command"})}},
       {{"name", "query"},
        {"description",
         "Read stored runs. No args: recent runs. With run: summary. Narrow with metric (id prefix), node "
         "(function|kernel|memcpy|alloc_bucket|device, ranked), trace (definition and provenance of one metric), "
         "events (time series), output (captured stdout/stderr tails), sql (one read-only SQLite statement over "
         "runs, metric_defs, metrics, nodes, events, relations), defs (metric registry by prefix)."},
        {"inputSchema",
         schema({{"run", {{"type", "string"}, {"description", "id | last | last~N | label | label~N"}}},
                 {"metric", {{"type", "string"}}},
                 {"node", {{"type", "string"}}},
                 {"sort", {{"type", "string"}, {"description", "metric used to rank nodes"}}},
                 {"top", {{"type", "integer"}, {"minimum", 1}}},
                 {"trace", {{"type", "string"}}},
                 {"events", {{"type", "string"}}},
                 {"output", {{"type", "boolean"}}},
                 {"sql", {{"type", "string"}}},
                 {"defs", {{"type", "string"}, {"description", "metric id prefix; empty string lists all"}}},
                 {"limit", {{"type", "integer"}, {"minimum", 1}}},
                 {"format", kFormat}})}},
       {{"name", "diff"},
        {"description",
         "Compare two runs metric by metric using each metric's better-direction. Returns significant changes, "
         "verdict (improvement|regression|trade-off), observation-state changes and context differences."},
        {"inputSchema",
         schema({{"a", {{"type", "string"}, {"description", "baseline run selector"}}},
                 {"b", {{"type", "string"}, {"description", "candidate run selector"}}},
                 {"threshold", {{"type", "number"}, {"description", "relative change considered significant, default 0.05"}}},
                 {"node", {{"type", "string"}, {"description", "compare nodes of this kind (e.g. function, kernel)"}}},
                 {"top", {{"type", "integer"}, {"minimum", 1}}},
                 {"all", {{"type", "boolean"}}},
                 {"rtol", {{"type", "number"}, {"minimum", 0}, {"description", "result files: numbers this close count as equal"}}},
                 {"atol", {{"type", "number"}, {"minimum", 0}}},
                 {"format", kFormat}},
                {"a", "b"})}}});
}

json mcp_call_tool(std::unique_ptr<Db>& db, const std::string& db_path, const json& params) {
  const std::string name = params["name"];
  const json a = params.value("arguments", json::object());
  const Budget b = Budget::mcp();
  try {
    if (!db) db = std::make_unique<Db>(db_path);
    const bool as_json = arg<std::string>(a, "format", "text") == "json";
    json out;
    std::string (*render)(const json&) = nullptr;
    if (name == "collect") {
      CollectArgs c;
      c.command = arg<std::vector<std::string>>(a, "command", {});
      c.label = arg<std::string>(a, "label", "");
      c.compare = arg<std::string>(a, "compare", "");
      c.setup = arg<std::vector<std::string>>(a, "setup", {});
      c.ignore_output = arg<std::string>(a, "ignore_output", "");
      c.cwd = arg<std::string>(a, "cwd", "");
      c.results = arg<std::vector<std::string>>(a, "result", {});
      c.rtol = arg<double>(a, "rtol", 0);
      c.atol = arg<double>(a, "atol", 0);
      c.repeat = arg<int>(a, "repeat", 1);
      c.timeout_s = arg<double>(a, "timeout_s", 0);
      c.interval_ms = arg<int>(a, "interval_ms", 100);
      c.deep = arg<std::vector<std::string>>(a, "deep", {});
      c.only = arg<std::vector<std::string>>(a, "only", {});
      out = collect(*db, c, b);
      render = render_collect;
    } else if (name == "query") {
      QueryArgs q;
      q.run = arg<std::string>(a, "run", "");
      q.metric = arg<std::string>(a, "metric", "");
      q.node = arg<std::string>(a, "node", "");
      q.sort = arg<std::string>(a, "sort", "");
      q.top = arg<int>(a, "top", 10);
      q.trace = arg<std::string>(a, "trace", "");
      q.events = arg<std::string>(a, "events", "");
      q.output = arg<bool>(a, "output", false);
      q.sql = arg<std::string>(a, "sql", "");
      q.limit = arg<int>(a, "limit", 10);
      if (a.contains("defs")) q.defs = arg<std::string>(a, "defs", "");
      out = query(*db, q, b);
      render = render_query;
    } else if (name == "diff") {
      DiffArgs d;
      d.a = arg<std::string>(a, "a", "");
      d.b = arg<std::string>(a, "b", "");
      if (d.a.empty() || d.b.empty()) throw std::invalid_argument("diff needs a and b");
      d.threshold = arg<double>(a, "threshold", 0.05);
      d.node = arg<std::string>(a, "node", "");
      d.top = arg<int>(a, "top", 10);
      d.all = arg<bool>(a, "all", false);
      d.rtol = arg<double>(a, "rtol", 0);
      d.atol = arg<double>(a, "atol", 0);
      out = diff(*db, d, b);
      render = render_diff;
    } else {
      return text_result("unknown tool: " + name, true);
    }
    std::string text = as_json ? out.dump(-1, ' ', false, json::error_handler_t::replace) : render(out);
    return text_result(fit_output(std::move(text), b.max_output_bytes));
  } catch (const std::exception& e) {
    return text_result(std::string("error: ") + e.what(), true);
  }
}

}  // namespace wz
