// CLI front end: argv -> CollectArgs/QueryArgs/DiffArgs -> the shared core -> text or JSON.

#include <algorithm>
#include <charconv>
#include <initializer_list>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "agent_rules.hpp"
#include "ops.hpp"

namespace wz {

int serve_mcp(const std::string& db_path);  // mcp/protocol.cpp

const char* const kUsage =
    "wz — a mirror for coding agents (native collectors + SQLite + MCP)\n"
    "\n"
    "  wz collect [opts] -- CMD [ARGS...]   run CMD under observation, store one run\n"
    "  wz run [opts] -- CMD [ARGS...]       same, brief report: drop-in for `time` (exit code passes through);\n"
    "                                       compares with the last run of the same command\n"
    "      --label L  --compare RUN (also diff against RUN)  --repeat N|auto  --timeout S  --interval MS  --cwd DIR\n"
    "      --repeat auto                 10 repetitions, 4 or more when they exceed 3 s, 30 s at most\n"
    "                                    (--repeat N > 1 runs once more, not timed, for hot functions)\n"
    "      --setup 'CMD ARGS'            run once before measuring, unobserved (e.g. a build)\n"
    "      --tee                         show CMD's own output as well; the report goes to stderr\n"
    "      --ignore-output REGEX         matching text does not count when outputs are compared, e.g. '[0-9.]+ ms'\n"
    "      --result FILE [--rtol R --atol A]   a file CMD writes, compared with the last run; JSON by value\n"
    "      --deep[=alloc,cuda]           deeper collectors: heap probe, CUDA kernels (default off)\n"
    "      --only cpu,memory,profile,... restrict shallow collectors (profile = hot functions)\n"
    "  wz query [RUN]                     summary: shallow everywhere, most used resource expanded\n"
    "      --metric PREFIX  --node KIND [--sort METRIC --top N]  --trace METRIC\n"
    "      --events NAME  --output  --sql 'SELECT ...'  --defs [PREFIX]  --limit N\n"
    "  wz diff A B [--threshold 0.05] [--node KIND] [--all] [--rtol R --atol A]\n"
    "  wz mcp                             MCP server (JSON-RPC over stdio)\n"
    "  wz --rules                         how to use wz: text for an agent to keep in its instructions\n"
    "\n"
    "  RUN: id | last | last~N | LABEL | LABEL~N     common: --db PATH (default $WZ_DB or the project's .wz/wz.db)  --json\n";

namespace {

struct Args {
  std::vector<std::string> v;
  std::size_t i = 0;
  bool done() const { return i >= v.size(); }
  const std::string& peek() const { return v[i]; }
  // "--opt value" or "--opt=value"
  bool opt(std::string_view name, std::string& out) {
    const std::string& a = v[i];
    if (a == name) {
      if (i + 1 >= v.size()) throw std::invalid_argument(std::string(name) + " needs a value");
      out = v[i + 1];
      i += 2;
      return true;
    }
    if (a.size() > name.size() && a.compare(0, name.size(), name) == 0 && a[name.size()] == '=') {
      out = a.substr(name.size() + 1);
      ++i;
      return true;
    }
    return false;
  }
  bool flag(std::string_view name) {
    if (v[i] != name) return false;
    ++i;
    return true;
  }
};

template <class T>
T number(const std::string& s, const char* what) {
  T v{};
  if constexpr (std::is_floating_point_v<T>) {
    try {
      std::size_t n = 0;
      v = static_cast<T>(std::stod(s, &n));
      if (n == s.size()) return v;
    } catch (...) {
    }
  } else if (auto r = std::from_chars(s.data(), s.data() + s.size(), v); r.ec == std::errc() && r.ptr == s.data() + s.size()) {
    return v;
  }
  throw std::invalid_argument(std::string(what) + ": not a number: " + s);
}

std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> out;
  std::size_t p = 0;
  while (p <= s.size()) {
    const auto c = s.find(',', p);
    std::string part = s.substr(p, c == std::string::npos ? std::string::npos : c - p);
    if (!part.empty()) out.push_back(part);
    if (c == std::string::npos) break;
    p = c + 1;
  }
  return out;
}

// Plain words run directly; quotes, &&, pipes etc. mean the caller wrote a shell command, so a shell runs it.
std::vector<std::string> setup_argv(const std::string& s) {
#ifndef _WIN32
  if (s.find_first_of("'\"\\|&;<>$`(){}*?~#\n") != std::string::npos) return {"/bin/sh", "-c", s};
#endif
  std::istringstream in(s);
  std::vector<std::string> out;
  for (std::string w; in >> w;) out.push_back(w);
  return out;
}

void print(const json& j, bool as_json, std::string (*render)(const json&), std::ostream& to = std::cout) {
  if (as_json) to << j.dump(-1, ' ', false, json::error_handler_t::replace) << "\n";
  else to << render(j);
  to.flush();
}

// "unknown option --repat (did you mean --repeat?)": the nearest known option within two edits.
std::string unknown_option(std::string_view cmd, const std::string& got, std::initializer_list<std::string_view> known) {
  auto dist = [](std::string_view x, std::string_view y) {
    std::vector<std::size_t> d(y.size() + 1);
    for (std::size_t j = 0; j <= y.size(); ++j) d[j] = j;
    for (std::size_t i = 1; i <= x.size(); ++i) {
      std::size_t diag = d[0];
      d[0] = i;
      for (std::size_t j = 1; j <= y.size(); ++j) {
        const std::size_t up = d[j];
        d[j] = std::min({d[j] + 1, d[j - 1] + 1, diag + (x[i - 1] == y[j - 1] ? 0 : 1)});
        diag = up;
      }
    }
    return d[y.size()];
  };
  const std::string name = got.substr(0, got.find('='));
  std::string_view best;
  std::size_t best_d = 3;
  for (std::string_view k : known)
    if (const std::size_t dd = dist(name, k); dd < best_d) {
      best_d = dd;
      best = k;
    }
  return std::string(cmd) + ": unknown option " + got + (best.empty() ? "" : " (did you mean " + std::string(best) + "?)");
}

int collect_cmd(Args& a, bool brief = false) {
  const std::string_view name = brief ? "run" : "collect";
  CollectArgs c;
  std::string db = Db::default_path(), v;
  bool as_json = false;
  while (!a.done()) {
    if (a.peek() == "--") {
      ++a.i;
      break;
    }
    if (a.peek().rfind("--", 0) != 0) break;
    if (a.opt("--db", db) || a.opt("--label", c.label) || a.opt("--cwd", c.cwd) || a.opt("--compare", c.compare) ||
        a.opt("--ignore-output", c.ignore_output))
      continue;
    if (a.opt("--result", v)) c.results.push_back(v);
    else if (a.opt("--rtol", v)) c.rtol = number<double>(v, "--rtol");
    else if (a.opt("--atol", v)) c.atol = number<double>(v, "--atol");
    else if (a.opt("--repeat", v)) c.repeat = v == "auto" ? 0 : std::max(1, number<int>(v, "--repeat"));
    else if (a.opt("--timeout", v)) c.timeout_s = number<double>(v, "--timeout");
    else if (a.opt("--interval", v)) c.interval_ms = number<int>(v, "--interval");
    else if (a.opt("--only", v)) c.only = split(v);
    else if (a.opt("--setup", v)) c.setup = setup_argv(v);
    else if (a.opt("--deep", v)) c.deep = split(v);
    else if (a.flag("--deep")) c.deep = {"all"};
    else if (a.flag("--tee")) c.tee = true;
    else if (a.flag("--json")) as_json = true;
    else
      throw std::invalid_argument(unknown_option(name, a.peek(), {"--db", "--label", "--cwd", "--compare", "--ignore-output",
                                                                  "--result", "--rtol", "--atol", "--repeat", "--timeout",
                                                                  "--interval", "--only", "--setup", "--deep", "--tee",
                                                                  "--json"}));
  }
  c.command.assign(a.v.begin() + static_cast<std::ptrdiff_t>(a.i), a.v.end());
  if (c.command.empty())
    throw std::invalid_argument(std::string(name) + ": missing command (wz " + std::string(name) + " -- CMD ...)");
  if (brief && c.compare.empty()) c.compare = "same";  // zero configuration: what changed since the last time
  Db d(db);
  const json j = collect(d, c, Budget::cli());
  print(j, as_json, brief ? render_collect_brief : render_collect, c.tee ? std::cerr : std::cout);
  const std::string st = j["status"];
  if (st == "timeout") return 124;
  if (st == "error") return j["exit_code"].is_null() ? 125 : j["exit_code"].get<int>();
  if (!j["term_signal"].is_null()) return 128 + j["term_signal"].get<int>();
  if (!j["exit_code"].is_null()) return j["exit_code"].get<int>();
  return st == "ok" ? 0 : 1;
}

int query_cmd(Args& a) {
  QueryArgs q;
  std::string db = Db::default_path(), v;
  bool as_json = false;
  while (!a.done()) {
    if (a.opt("--db", db) || a.opt("--metric", q.metric) || a.opt("--node", q.node) || a.opt("--sort", q.sort) ||
        a.opt("--trace", q.trace) || a.opt("--events", q.events) || a.opt("--sql", q.sql))
      continue;
    if (a.opt("--top", v)) q.top = number<int>(v, "--top");
    else if (a.opt("--limit", v)) q.limit = number<int>(v, "--limit");
    else if (a.flag("--output")) q.output = true;
    else if (a.flag("--json")) as_json = true;
    else if (a.flag("--defs")) {
      q.defs = "";
      if (!a.done() && a.peek().rfind("--", 0) != 0) q.defs = a.v[a.i++];
    } else if (a.peek().rfind("--", 0) == 0) throw std::invalid_argument("query: unknown option " + a.peek());
    else if (q.run.empty()) q.run = a.v[a.i++];
    else throw std::invalid_argument("query: unexpected argument " + a.peek());
  }
  if (q.defs) {  // the registry is compiled in; no database needed
    print(query_defs(*q.defs), as_json, render_query);
    return 0;
  }
  Db d(db, true);
  print(query(d, q, Budget::cli()), as_json, render_query);
  return 0;
}

int diff_cmd(Args& a) {
  DiffArgs dfa;
  std::string db = Db::default_path(), v;
  bool as_json = false;
  std::vector<std::string> pos;
  while (!a.done()) {
    if (a.opt("--db", db) || a.opt("--node", dfa.node)) continue;
    if (a.opt("--threshold", v)) dfa.threshold = number<double>(v, "--threshold");
    else if (a.opt("--rtol", v)) dfa.rtol = number<double>(v, "--rtol");
    else if (a.opt("--atol", v)) dfa.atol = number<double>(v, "--atol");
    else if (a.opt("--top", v)) dfa.top = number<int>(v, "--top");
    else if (a.flag("--all")) dfa.all = true;
    else if (a.flag("--json")) as_json = true;
    else if (a.peek().rfind("--", 0) == 0) throw std::invalid_argument("diff: unknown option " + a.peek());
    else pos.push_back(a.v[a.i++]);
  }
  if (pos.size() == 1) pos.insert(pos.begin(), pos[0] == "last" ? "last~1" : "last");
  if (pos.size() != 2) throw std::invalid_argument("diff: need two runs (wz diff A B)");
  dfa.a = pos[0];
  dfa.b = pos[1];
  Db d(db, true);
  print(diff(d, dfa, Budget::cli()), as_json, render_diff);
  return 0;
}

}  // namespace

int cli_main(int argc, char** argv) {
  Args a;
  for (int i = 1; i < argc; ++i) a.v.emplace_back(argv[i]);
  if (a.done() || a.peek() == "--help" || a.peek() == "-h" || a.peek() == "help") {
    std::fputs(kUsage, a.done() ? stderr : stdout);
    return a.done() ? 2 : 0;
  }
  if (a.peek() == "--version" || a.peek() == "-V") {
    std::printf("wz %s (sqlite %s)\n", WZ_VERSION, sqlite_version().c_str());
    return 0;
  }
  if (a.peek() == "--rules") {
    std::fputs(kAgentRules, stdout);
    return 0;
  }
  const std::string cmd = a.v[a.i++];
  try {
    if (cmd == "collect") return collect_cmd(a);
    if (cmd == "run") return collect_cmd(a, true);
    if (cmd == "query") return query_cmd(a);
    if (cmd == "diff") return diff_cmd(a);
    if (cmd == "mcp") {
      std::string db = Db::default_path();
      while (!a.done())
        if (!a.opt("--db", db)) throw std::invalid_argument("mcp: unknown option " + a.peek());
      return serve_mcp(db);
    }
    throw std::invalid_argument("unknown command '" + cmd + "'");
  } catch (const std::invalid_argument& e) {
    std::fprintf(stderr, "wz: %s\n(see wz --help)\n", e.what());
    return 2;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "wz: %s\n", e.what());
    return cmd == "collect" ? 125 : 1;
  }
}

}  // namespace wz
