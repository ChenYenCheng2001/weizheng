// query: shallow-everywhere summary that expands only the group with the largest share of a capacity, plus
// targeted views (metric prefix, nodes, trace, events, read-only SQL, registry).

#include <sqlite3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>

#include "clock.hpp"
#include "metrics.hpp"
#include "ops.hpp"

namespace wz {
namespace {

std::string strip_group(std::string_view id) {
  const auto p = id.find('.');
  return std::string(p == std::string_view::npos ? id : id.substr(p + 1));
}

json parse_or_empty(const std::string& s) {
  auto j = json::parse(s, nullptr, false);
  return j.is_discarded() ? json::object() : j;
}

bool is_resource_node(const std::string& kind) { return kind == "run" || kind == "device"; }

// Metrics used only as capacity references are shown inside "(x% of cap)" instead.
bool is_capacity_only(const MetricDef& d) {
  if (d.type != Type::Info) return false;
  for (const auto& m : kMetrics)
    if (m.capacity_ref == d.id) return true;
  return false;
}

std::string primary_metric(std::string_view kind) {
  if (kind == "function") return "instruction.profile.self_ratio";
  if (kind == "kernel") return "cuda.kernel.time";
  if (kind == "memcpy") return "cuda.memcpy.time";
  if (kind == "alloc_bucket") return "memory.alloc.bucket.count";
  if (kind == "device") return "gpu.memory.used.sampled_max";
  return {};
}

std::string_view detail_kind_of(std::string_view group) {
  if (group == "instruction") return "function";
  if (group == "cuda") return "kernel";
  if (group == "memory") return "alloc_bucket";
  return {};
}

struct Share {
  double share = -1, capacity = 0;
};

class Index {
 public:
  explicit Index(const std::vector<MetricRow>& rows) {
    for (const auto& r : rows)
      if (r.value) by_[{r.metric, r.node_kind + "\x1f" + r.node_key}] = *r.value;
  }
  std::optional<double> get(const std::string& metric, const MetricRow& near) const {
    if (auto it = by_.find({metric, near.node_kind + "\x1f" + near.node_key}); it != by_.end()) return it->second;
    if (auto it = by_.find({metric, std::string("run\x1frun")}); it != by_.end()) return it->second;
    return std::nullopt;
  }
  Share share(const MetricRow& r, double wall) const {
    const MetricDef* d = find_metric(r.metric);
    if (!d || !r.value) return {};
    if (!d->capacity_ref.empty())
      if (auto cap = get(std::string(d->capacity_ref), r); cap && *cap > 0) return {*r.value / *cap, *cap};
    if (d->unit == "s" && d->type == Type::Counter && group_of(d->id) != "time" && wall > 0)
      return {*r.value / wall, wall};
    return {};
  }

 private:
  std::map<std::pair<std::string, std::string>, double> by_;
};

json item(const MetricRow& r, const Index& idx, double wall) {
  const MetricDef* d = find_metric(r.metric);
  json j = {{"metric", r.metric}, {"node", r.node_kind == "run" ? "run" : r.node_key}, {"value", opt_json(r.value)},
            {"unit", d ? d->unit : ""}};
  if (r.node_kind != "run") j["node_name"] = r.node_name;
  if (r.error) j["error"] = *r.error;
  if (r.samples > 1) j["samples"] = r.samples;
  if (!r.reason.empty()) j["note"] = r.reason;
  if (auto s = idx.share(r, wall); s.share >= 0) {
    j["share"] = s.share;
    j["capacity"] = s.capacity;
  }
  return j;
}

json unknown_groups(const std::vector<MetricRow>& rows, std::vector<std::string>& off) {
  // Compress identical (status, reason) per group into "group.*".
  std::map<std::pair<std::string, std::string>, std::vector<std::string>> by_reason;
  std::map<std::string, std::size_t> group_size;
  std::set<std::string> offs;
  for (const auto& m : kMetrics) ++group_size[std::string(group_of(m.id))];
  std::set<std::string> listed;
  for (const auto& r : rows) {
    if (r.status == "ok" || !is_resource_node(r.node_kind)) continue;
    if (r.status == "not_collected") {
      if (auto p = r.reason.find("--deep="); p != std::string::npos)
        offs.insert(r.reason.substr(p + 7, r.reason.find(')', p) - p - 7));
      else offs.insert(std::string(group_of(r.metric)));
      continue;
    }
    if (!listed.insert(r.metric).second) continue;
    by_reason[{r.status, r.reason}].push_back(r.metric);
  }
  off.assign(offs.begin(), offs.end());
  json out = json::array();
  for (auto& [k, ids] : by_reason) {
    std::map<std::string, std::vector<std::string>> per_group;
    for (auto& id : ids) per_group[std::string(group_of(id))].push_back(id);
    json names = json::array();
    for (auto& [g, v] : per_group) {
      if (v.size() == group_size[g] && v.size() > 1) names.push_back(g + ".*");
      else
        for (auto& id : v) names.push_back(id);
    }
    json u = {{"metrics", names}, {"status", k.first}, {"reason", k.second}};
    // "reason [via: X; needs: Y]": where the observation could come from, for whoever wants to go on.
    if (const auto at = k.second.find(" [via: "); at != std::string::npos && k.second.back() == ']') {
      const std::string lead = k.second.substr(at + 7, k.second.size() - at - 8);
      const auto sep = lead.find("; needs: ");
      u["reason"] = k.second.substr(0, at);
      u["via"] = lead.substr(0, sep);
      if (sep != std::string::npos) u["needs"] = lead.substr(sep + 9);
    }
    out.push_back(u);
  }
  return out;
}

json node_listing(const std::vector<MetricRow>& rows, std::string_view kind, std::string sort, int top,
                  const Db* db = nullptr, int64_t run = 0) {
  const bool chosen = !sort.empty();
  if (!chosen) sort = primary_metric(kind);
  struct N {
    std::string key, name;
    json metrics = json::object();
    double rank = -INFINITY;
  };
  std::map<std::string, N> nodes;
  if (db) {  // include nodes that carry no metrics (process, dso), with their attributes
    Stmt s = db->prepare("SELECT key, name, attrs FROM nodes WHERE run_id=?1 AND kind=?2");
    s.bind(1, run).bind(2, kind);
    while (s.step()) {
      N& n = nodes[s.text(0)];
      n.key = s.text(0);
      n.name = s.text(1);
      if (auto a = json::parse(s.text(2), nullptr, false); a.is_object() && !a.empty() && !primary_metric(kind).size())
        for (auto& [k, v] : a.items())
          if (v.is_number()) n.metrics[k] = v;
    }
  }
  for (const auto& r : rows) {
    if (r.node_kind != kind) continue;
    N& n = nodes[r.node_key];
    n.key = r.node_key;
    n.name = r.node_name;
    n.metrics[r.metric] = opt_json(r.value);
    if (r.metric == sort && r.value) n.rank = *r.value;
  }
  if (chosen) {  // an unranked list that looks ranked is worse than an error
    std::set<std::string> have;
    for (const auto& r : rows)
      if (r.node_kind == kind) have.insert(r.metric);
    if (!have.count(sort)) {
      std::string list;
      for (const auto& m : have) list += (list.empty() ? "" : ", ") + m;
      throw std::runtime_error("cannot sort " + std::string(kind) + " nodes by '" + sort + "'" +
                               (list.empty() ? ": they have no metrics in this run" : "; they have: " + list));
    }
  }
  std::vector<N*> v;
  for (auto& [k, n] : nodes) v.push_back(&n);
  std::sort(v.begin(), v.end(), [](N* a, N* b) { return a->rank > b->rank; });
  json out = json::array();
  for (std::size_t i = 0; i < v.size() && static_cast<int>(i) < top; ++i)
    out.push_back({{"key", v[i]->key}, {"name", v[i]->name}, {"metrics", v[i]->metrics}});
  json j = {{"kind", kind}, {"sort", sort}, {"total", nodes.size()}, {"nodes", out}};
  if (nodes.empty()) {  // explicit: say why there is nothing, never an empty list alone
    std::string why = "this run has no " + std::string(kind) + " nodes";
    for (const auto& r : rows)
      if (r.metric == sort && r.node_kind == "run" && r.status != "ok") why = r.status + ": " + r.reason;
    j["reason"] = why;
  }
  return j;
}

json summary(const Db& db, int64_t run, const Budget& b) {
  const auto rows = load_metrics(db, run);
  const Index idx(rows);
  double wall = 0;
  for (const auto& r : rows)
    if (r.metric == "time.wall" && r.value) wall = *r.value;

  const bool gpu_attributed = target_uses_gpu(rows);
  std::map<std::string, json> items;  // group -> shallow items
  std::map<std::string, std::pair<double, std::string>> largest;  // group -> largest share of a capacity, and its metric
  std::map<std::string, json> all_items;  // group -> every resource-node item
  for (const auto& r : rows) {
    if (r.status != "ok" || !is_resource_node(r.node_kind)) continue;
    const MetricDef* d = find_metric(r.metric);
    if (!d) continue;
    const std::string g(group_of(d->id));
    const json it = item(r, idx, wall);
    if (d->parent != g && !is_capacity_only(*d)) all_items[g].push_back(it);  // what expansion adds
    if (it.contains("share") && (d->scope != "device" || gpu_attributed)) {
      auto& s = largest[g];
      if (it["share"].get<double>() > s.first) s = {it["share"].get<double>(), r.metric};
    }
    if (d->parent == g && !is_capacity_only(*d)) items[g].push_back(it);
  }
  json groups = json::array();
  std::string top_group;  // what to show more of; a large share is not yet a bottleneck
  double top_share = 0;
  for (auto g : kGroups) {
    const std::string gs(g);
    if (!items.count(gs)) continue;
    json grp = {{"group", gs}, {"items", items[gs]}};
    if (gs == "gpu" && !gpu_attributed) {
      grp["attribution"] = "device-wide";  // other processes, idle draw
    } else if (auto it = largest.find(gs); it != largest.end()) {
      grp["share"] = it->second.first;
      grp["share_metric"] = it->second.second;
      if (it->second.first > top_share) {
        top_share = it->second.first;
        top_group = gs;
      }
    }
    groups.push_back(grp);
  }
  std::vector<std::string> off;
  json j = {{"view", "summary"}, {"run", run_header(db, run)}, {"groups", groups},
            {"unknown", unknown_groups(rows, off)}, {"off", off}};
  // Where CPU time goes, at the shallowest code level: top functions by self samples.
  if (json hot = node_listing(rows, "function", "", 3); !hot["nodes"].empty()) {
    j["hot"] = hot["nodes"];
    for (const auto& r : rows)
      if (r.metric == "instruction.profile.samples" && r.node_kind == "run" && r.value) j["hot_samples"] = *r.value;
  }
  {  // Where the GPU's time goes (deep 'cuda'): kernels and copies by their total time.
    std::map<std::pair<std::string, std::string>, json> work;
    for (const auto& r : rows) {
      if (r.status != "ok" || !r.value || (r.node_kind != "kernel" && r.node_kind != "memcpy")) continue;
      json& w = work[{r.node_kind, r.node_key}];
      w["name"] = r.node_kind == "memcpy" ? "copy " + r.node_name : r.node_name;
      if (r.metric == "cuda.kernel.time" || r.metric == "cuda.memcpy.time") w["time_s"] = *r.value;
      if (r.metric == "cuda.kernel.count" || r.metric == "cuda.memcpy.count") w["count"] = *r.value;
    }
    json list = json::array();
    for (auto& [k, w] : work)
      if (w.contains("time_s")) list.push_back(w);
    std::sort(list.begin(), list.end(), [](const json& x, const json& y) { return x["time_s"] > y["time_s"]; });
    if (list.size() > 3) list.erase(list.begin() + 3, list.end());
    if (!list.empty()) j["gpu_work"] = list;
  }
  // Another program on the GPU changes the time, whatever the measured program does.
  if (const std::string others = other_gpu_processes(db, run); !others.empty())
    j["warnings"] = json::array({"other programs used the GPU during this run (" + others + "): the time depends on them too"});
  {  // Host accounting bias that affects every CPU-time metric of this run: say it, do not hide it.
    Stmt e = db.prepare("SELECT json_extract(env, '$.cpu_clock_ratio') FROM runs WHERE id=?1");
    e.bind(1, run);
    if (e.step() && !e.null(0) && std::fabs(e.f64(0) - 1.0) > 0.02) {
      char w[200];
      std::snprintf(w, sizeof w,
                    "host CPU-time accounting runs %+.1f%% vs wall clock (calibrated): time.cpu and cpu.cores are "
                    "as the kernel reports them",
                    (e.f64(0) - 1.0) * 100);
      if (!j.contains("warnings")) j["warnings"] = json::array();
      j["warnings"].push_back(w);
    }
  }
  {
    Stmt c = db.prepare("SELECT json_extract(conditions, '$.sampling') FROM runs WHERE id=?1");
    c.bind(1, run);
    if (c.step() && !c.null(0) && c.text(0) == "timed") {
      if (!j.contains("warnings")) j["warnings"] = json::array();
      j["warnings"].push_back("timed while sampling hot functions, which can change the time; --repeat 2 or more does not");
    }
  }
  if (const Samples samples = load_samples(db, run); samples.count("time.wall") && samples.at("time.wall").size() >= 3) {
    const auto& v = samples.at("time.wall");
    const double mean = std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size());
    double ss = 0;
    for (double x : v) ss += (x - mean) * (x - mean);
    const double spread = mean > 0 ? std::sqrt(ss / static_cast<double>(v.size() - 1)) / mean : 0;
    if (spread >= 0.1) {
      char w[120];
      std::snprintf(w, sizeof w, "wall time varies by %.0f%% between repetitions: small changes cannot be seen", spread * 100);
      if (!j.contains("warnings")) j["warnings"] = json::array();
      j["warnings"].push_back(w);
    }
  }
  if (!top_group.empty()) {
    json ex = {{"group", top_group}, {"share", top_share}, {"share_metric", largest[top_group].second},
               {"items", all_items.count(top_group) ? all_items[top_group] : json::array()}};
    if (auto k = detail_kind_of(top_group); !k.empty()) {
      json nl = node_listing(rows, k, "", std::min(5, b.max_rows));
      if (!nl["nodes"].empty()) ex["nodes"] = nl;
    }
    if (!ex["items"].empty() || ex.contains("nodes")) j["expanded"] = ex;
  }
  return j;
}

json runs_view(const Db& db, int limit) {
  Stmt s = db.prepare(
      "SELECT r.id, r.label, r.status, r.exit_code, r.command, r.started_at_ns, m.value "
      "FROM runs r LEFT JOIN nodes n ON n.run_id=r.id AND n.kind='run' "
      "LEFT JOIN metrics m ON m.run_id=r.id AND m.node_id=n.id AND m.metric_id='time.wall' "
      "ORDER BY r.id DESC LIMIT ?1");
  s.bind(1, limit);
  json runs = json::array();
  while (s.step())
    runs.push_back({{"id", s.i64(0)},
                    {"label", s.null(1) ? json(nullptr) : json(s.text(1))},
                    {"status", s.text(2)},
                    {"exit_code", opt_json(s.opt_i64(3))},
                    {"command", parse_or_empty(s.text(4))},
                    {"started_at_ns", s.i64(5)},
                    {"wall_s", opt_json(s.opt_f64(6))}});
  return {{"view", "runs"}, {"runs", runs}};
}

json trace_view(const Db& db, int64_t run, const std::string& metric) {
  const MetricDef* d = find_metric(metric);
  if (!d) throw std::runtime_error("unknown metric '" + metric + "' (see `wz query --defs`)");
  json def = {{"id", d->id},         {"version", d->version},          {"parent", d->parent},
              {"unit", d->unit},     {"source", d->source},            {"scope", d->scope},
              {"type", to_string(d->type)}, {"agg", to_string(d->agg)}, {"direction", to_string(d->dir)},
              {"fidelity", to_string(d->fidelity)}, {"capacity_ref", d->capacity_ref},
              {"limitations", d->limitations}};
  Stmt s = db.prepare(
      "SELECT n.id, n.kind, n.key, n.name, m.value, m.status, m.reason, m.samples, m.error, m.t_ns, m.def_version "
      "FROM metrics m JOIN nodes n ON n.id=m.node_id WHERE m.run_id=?1 AND m.metric_id=?2 ORDER BY n.kind, n.key");
  s.bind(1, run).bind(2, metric);
  json obs = json::array();
  std::vector<int64_t> node_ids;
  while (s.step()) {
    node_ids.push_back(s.i64(0));
    obs.push_back({{"node", s.text(1) + ":" + s.text(2)}, {"node_name", s.text(3)}, {"value", opt_json(s.opt_f64(4))},
                   {"status", s.text(5)}, {"reason", s.text(6)}, {"samples", s.i64(7)},
                   {"error", opt_json(s.opt_f64(8))}, {"t_ns", opt_json(s.opt_i64(9))}, {"def_version", s.i64(10)}});
    if (obs.size() >= 20) break;
  }
  json rel = json::array();
  Stmt r = db.prepare(
      "SELECT r.kind, a.kind||':'||a.key, b.kind||':'||b.key, r.evidence FROM relations r "
      "JOIN nodes a ON a.id=r.src JOIN nodes b ON b.id=r.dst WHERE r.src=?1 OR r.dst=?1 LIMIT 10");
  for (int64_t id : node_ids) {
    r.bind(1, id);
    while (r.step()) rel.push_back({{"kind", r.text(0)}, {"src", r.text(1)}, {"dst", r.text(2)}, {"evidence", r.text(3)}});
    r.reset();
  }
  Stmt e = db.prepare("SELECT name, count(*) FROM events WHERE run_id=?1 AND (name=?2 OR ?2 LIKE name||'%') GROUP BY name");
  e.bind(1, run).bind(2, metric);
  json events = json::object();
  while (e.step()) events[e.text(0)] = e.i64(1);
  Stmt c = db.prepare("SELECT clock_offset_ns, clock_error_ns, started_at_ns, conditions, env FROM runs WHERE id=?1");
  c.bind(1, run);
  c.step();
  const json cond = parse_or_empty(c.text(3));
  json ctx = {{"clock_offset_ns", c.i64(0)}, {"clock_error_ns", c.i64(1)}, {"started_at_ns", c.i64(2)},
              {"interval_ms", cond.value("interval_ms", 0)}, {"repeat", cond.value("repeat", 1)},
              {"user_space_only", cond.value("user_space_only", true)}, {"env", parse_or_empty(c.text(4))}};
  return {{"view", "trace"}, {"run", run}, {"definition", def}, {"observations", obs}, {"relations", rel},
          {"events", events}, {"context", ctx}};
}

json events_view(const Db& db, int64_t run, const std::string& name, const Budget& b) {
  Stmt s = db.prepare(
      "SELECT n.kind||':'||n.key, e.kind, e.t_ns, e.dur_ns, e.value, e.attrs FROM events e JOIN nodes n ON n.id=e.node_id "
      "WHERE e.run_id=?1 AND (e.name=?2 OR substr(e.name,1,length(?2)+1)=?2||'.') ORDER BY n.id, e.t_ns");
  s.bind(1, run).bind(2, name);
  struct Series {
    std::vector<std::pair<int64_t, double>> pts;
  };
  std::map<std::string, Series> series;
  std::map<std::string, std::pair<int64_t, double>> spans;  // name -> count, total dur s
  int64_t span_count = 0;
  while (s.step()) {
    if (s.text(1) == "span") {
      const json a = parse_or_empty(s.text(5));
      auto& sp = spans[a.value("name", "?")];
      ++sp.first;
      sp.second += static_cast<double>(s.opt_i64(3).value_or(0)) / 1e9;
      ++span_count;
    } else {
      series[s.text(0)].pts.push_back({s.i64(2), s.opt_f64(4).value_or(NAN)});
    }
  }
  json out = json::array();
  const std::size_t max_pts = 24;
  for (auto& [node, se] : series) {
    auto& p = se.pts;
    double mn = INFINITY, mx = -INFINITY, sum = 0;
    for (auto& [t, v] : p) {
      mn = std::min(mn, v);
      mx = std::max(mx, v);
      sum += v;
    }
    json pts = json::array();
    const std::size_t step = (p.size() + max_pts - 1) / max_pts;
    for (std::size_t i = 0; i < p.size(); i += std::max<std::size_t>(step, 1)) {
      std::size_t best = i;  // keep the bucket maximum so spikes survive downsampling
      for (std::size_t k = i; k < std::min(p.size(), i + step); ++k)
        if (p[k].second > p[best].second) best = k;
      pts.push_back({static_cast<double>(p[best].first) / 1e9, p[best].second});
    }
    out.push_back({{"node", node}, {"count", p.size()}, {"min", mn}, {"max", mx},
                   {"mean", sum / static_cast<double>(p.size())}, {"points", pts}});
  }
  std::vector<std::pair<double, std::string>> ranked;
  for (auto& [n, v] : spans) ranked.push_back({v.second, n});
  std::sort(ranked.rbegin(), ranked.rend());
  json top = json::array();
  for (std::size_t i = 0; i < ranked.size() && static_cast<int>(i) < std::min(10, b.max_rows); ++i)
    top.push_back({{"name", ranked[i].second}, {"count", spans[ranked[i].second].first}, {"total_s", ranked[i].first}});
  return {{"view", "events"}, {"run", run}, {"name", name}, {"series", out}, {"spans", span_count}, {"span_top", top}};
}

int sql_authorizer(void*, int action, const char* a, const char*, const char*, const char*) {
  if (action == SQLITE_ATTACH || action == SQLITE_DETACH) return SQLITE_DENY;
  if (action == SQLITE_PRAGMA) {
    const std::string p = a ? a : "";
    return (p == "table_info" || p == "table_list" || p == "index_list" || p == "user_version") ? SQLITE_OK : SQLITE_DENY;
  }
  return SQLITE_OK;
}

json sql_view(const Db& rw, const std::string& sql, const Budget& b) {
  Db db(rw.path(), true);  // separate read-only connection
  sqlite3_set_authorizer(db.raw(), sql_authorizer, nullptr);
  const int64_t deadline = mono_ns() + int64_t{b.max_sql_ms} * 1'000'000;
  int64_t dl = deadline;
  sqlite3_progress_handler(
      db.raw(), 1000, [](void* p) { return mono_ns() > *static_cast<int64_t*>(p) ? 1 : 0; }, &dl);
  const char* tail = nullptr;
  sqlite3_stmt* raw = nullptr;
  if (sqlite3_prepare_v2(db.raw(), sql.c_str(), static_cast<int>(sql.size()), &raw, &tail) != SQLITE_OK)
    throw std::runtime_error(std::string("sql: ") + sqlite3_errmsg(db.raw()));
  sqlite3_finalize(raw);
  if (tail && std::string_view(tail).find_first_not_of(" \t\r\n;") != std::string_view::npos)
    throw std::runtime_error("sql: one statement per query");
  Stmt s = db.prepare(sql);
  if (!s.readonly()) throw std::runtime_error("sql: read-only statements only");
  json cols = json::array(), rows = json::array();
  for (int c = 0; c < s.columns(); ++c) cols.push_back(s.column_name(c));
  bool more = false;
  try {
    while (s.step()) {
      if (static_cast<int>(rows.size()) >= b.max_rows) {
        more = true;
        break;
      }
      json row = json::array();
      for (int c = 0; c < s.columns(); ++c) {
        switch (s.column_type(c)) {
          case SQLITE_NULL: row.push_back(nullptr); break;
          case SQLITE_INTEGER: row.push_back(s.i64(c)); break;
          case SQLITE_FLOAT: row.push_back(s.f64(c)); break;
          default: {
            std::string t = s.text(c);
            if (t.size() > 300) t = t.substr(0, 297) + "...";
            row.push_back(t);
          }
        }
      }
      rows.push_back(row);
    }
  } catch (const std::exception& e) {
    if (mono_ns() > deadline) throw std::runtime_error("sql: exceeded time budget (" + std::to_string(b.max_sql_ms) + " ms)");
    throw;
  }
  return {{"view", "sql"}, {"columns", cols}, {"rows", rows}, {"truncated", more}};
}

json defs_view(const std::string& prefix) {
  json out = json::array();
  for (const auto& m : kMetrics) {
    if (!prefix.empty() && m.id != prefix && m.id.substr(0, prefix.size() + 1) != prefix + ".") continue;
    out.push_back({{"id", m.id}, {"v", m.version}, {"unit", m.unit}, {"type", to_string(m.type)},
                   {"agg", to_string(m.agg)}, {"dir", to_string(m.dir)}, {"fidelity", to_string(m.fidelity)},
                   {"source", m.source}, {"scope", m.scope}, {"capacity", m.capacity_ref},
                   {"limitations", m.limitations}});
  }
  return {{"view", "defs"}, {"defs", out}};
}

}  // namespace

// ---- shared helpers ----
std::string fmt_num(double v) {
  char b[48];
  const double a = std::fabs(v);
  if (a >= 1e12) std::snprintf(b, sizeof b, "%.3gT", v / 1e12);
  else if (a >= 1e9) std::snprintf(b, sizeof b, "%.3gG", v / 1e9);
  else if (a >= 1e6) std::snprintf(b, sizeof b, "%.3gM", v / 1e6);
  else if (a >= 1e4) std::snprintf(b, sizeof b, "%.3gk", v / 1e3);
  else if (a == std::floor(a)) std::snprintf(b, sizeof b, "%.0f", v);
  else std::snprintf(b, sizeof b, "%.3g", v);
  return b;
}

std::string fmt_value(double v, std::string_view unit) {
  char b[64];
  const double a = std::fabs(v);
  if (unit == "bytes") {
    const char* u[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    int i = 0;
    double x = v;
    while (std::fabs(x) >= 1024 && i < 4) {
      x /= 1024;
      ++i;
    }
    std::snprintf(b, sizeof b, i ? "%.3g %s" : "%.0f %s", x, u[i]);
  } else if (unit == "s") {
    if (a == 0) std::snprintf(b, sizeof b, "0 s");
    else if (a < 1e-3) std::snprintf(b, sizeof b, "%.3g us", v * 1e6);
    else if (a < 1) std::snprintf(b, sizeof b, "%.3g ms", v * 1e3);
    else std::snprintf(b, sizeof b, "%.3g s", v);
  } else if (unit == "percent") {
    std::snprintf(b, sizeof b, "%.3g%%", v);
  } else if (unit == "count") {
    return fmt_num(v);
  } else if (unit == "ratio") {
    std::snprintf(b, sizeof b, "%.3g", v);
  } else if (unit == "celsius") {
    std::snprintf(b, sizeof b, "%.3g C", v);
  } else {
    std::snprintf(b, sizeof b, a >= 1000 ? "%.0f %s" : "%.3g %s", v, std::string(unit).c_str());
  }
  return b;
}

bool target_uses_gpu(const std::vector<MetricRow>& rows) {
  // WSL/WDDM reports no per-process GPU memory, so a rise of the whole device has to do there. A CUDA context
  // alone took 143 MiB; over 16 CPU-only runs other processes moved the device by at most 61 MiB.
  constexpr double kContextBytes = 100.0 * 1024 * 1024;
  bool known = false;  // WDDM says per process whether it uses the GPU, so nothing has to be guessed
  for (const auto& r : rows) {
    if (r.status != "ok" || !r.value) continue;
    if (r.metric == "gpu.process.memory.dedicated.sampled_max" || r.metric == "gpu.process.engine.time") {
      known = true;
      if (*r.value > 0) return true;
    }
  }
  for (const auto& r : rows) {
    if (r.status != "ok" || !r.value) continue;
    if ((r.metric == "gpu.memory.process.sampled_max" || r.metric == "cuda.kernel.count" ||
         r.metric == "cuda.memcpy.count") && *r.value > 0)
      return true;
    if (!known && r.metric == "gpu.memory.used.delta_max" && *r.value >= kContextBytes) return true;
  }
  return false;
}

std::string other_gpu_processes(const Db& db, int64_t run) {
  Stmt seen = db.prepare(
      "SELECT 1 FROM metrics WHERE run_id=?1 AND metric_id='gpu.others.sampled_max' AND status='ok' AND value>0");
  seen.bind(1, run);
  if (!seen.step()) return "";
  Stmt s = db.prepare("SELECT name FROM nodes WHERE run_id=?1 AND kind='other_process' ORDER BY name");
  s.bind(1, run);
  std::string names;
  int n = 0;
  while (s.step())
    if (n++ < 3) names += (names.empty() ? "" : ", ") + s.text(0);
  if (n > 3) names += " and " + std::to_string(n - 3) + " more";
  return names.empty() ? "not named" : names;
}

Samples load_samples(const Db& db, int64_t run) {
  Stmt s = db.prepare("SELECT conditions FROM runs WHERE id=?1");
  s.bind(1, run);
  Samples out;
  if (!s.step()) return out;
  const json cond = parse_or_empty(s.text(0));
  if (const auto it = cond.find("samples"); it != cond.end() && it->is_object())
    for (const auto& [metric, values] : it->items())
      if (values.is_array())
        for (const auto& v : values)
          if (v.is_number()) out[metric].push_back(v.get<double>());
  return out;
}

std::vector<MetricRow> load_metrics(const Db& db, int64_t run, std::string_view prefix) {
  Stmt s = db.prepare(
      "SELECT m.metric_id, n.kind, n.key, n.name, m.value, m.error, m.status, m.reason, m.samples "
      "FROM metrics m JOIN nodes n ON n.id = m.node_id WHERE m.run_id = ?1 AND "
      "(?2 = '' OR m.metric_id = ?2 OR substr(m.metric_id, 1, length(?2) + 1) = ?2 || '.') "
      "ORDER BY n.kind <> 'run', n.kind, n.key, m.metric_id");
  s.bind(1, run).bind(2, prefix);
  std::vector<MetricRow> rows;
  while (s.step())
    rows.push_back({s.text(0), s.text(1), s.text(2), s.text(3), s.opt_f64(4), s.opt_f64(5), s.text(6), s.text(7), s.i64(8)});
  // Registry order within a node: parents before children, as declared.
  auto order = [](const std::string& id) {
    const MetricDef* d = find_metric(id);
    return d ? d - kMetrics : static_cast<std::ptrdiff_t>(kMetricCount);
  };
  std::stable_sort(rows.begin(), rows.end(), [&](const MetricRow& a, const MetricRow& b) {
    const bool ra = a.node_kind != "run", rb = b.node_kind != "run";
    if (ra != rb) return ra < rb;
    if (a.node_kind != b.node_kind) return a.node_kind < b.node_kind;
    if (a.node_key != b.node_key) return a.node_key < b.node_key;
    return order(a.metric) < order(b.metric);
  });
  return rows;
}

json run_header(const Db& db, int64_t run) {
  Stmt s = db.prepare(
      "SELECT r.id, r.label, r.status, r.exit_code, r.term_signal, r.command, r.cwd, r.started_at_ns, r.conditions, m.value, "
      "r.stdout_tail, r.stdout_bytes, r.stdout_sha256 "
      "FROM runs r LEFT JOIN nodes n ON n.run_id=r.id AND n.kind='run' "
      "LEFT JOIN metrics m ON m.run_id=r.id AND m.node_id=n.id AND m.metric_id='time.wall' WHERE r.id=?1");
  s.bind(1, run);
  if (!s.step()) throw std::runtime_error("no run " + std::to_string(run));
  const json cond = parse_or_empty(s.text(8));
  // Last lines of stdout (≤ 3 lines, ≤ 240 B), so one collect both measures and shows the result.
  std::string out = s.text(10);
  out.erase(std::remove(out.begin(), out.end(), '\r'), out.end());  // CRLF -> LF for display
  while (!out.empty() && out.back() == '\n') out.pop_back();
  std::size_t cut = out.size();
  for (int lines = 0; lines < 3 && cut != std::string::npos && cut > 0; ++lines) cut = out.rfind('\n', cut - 1);
  if (cut != std::string::npos && cut < out.size()) out = out.substr(cut + 1);
  if (out.size() > 240) out = "..." + out.substr(out.size() - 237);
  return {{"id", s.i64(0)},
          {"stdout_last", out},
          {"stdout_bytes", opt_json(s.opt_i64(11))},
          {"stdout_sha256", s.null(12) ? json() : json(s.text(12))},
          {"label", s.null(1) ? json(nullptr) : json(s.text(1))},
          {"status", s.text(2)},
          {"exit_code", opt_json(s.opt_i64(3))},
          {"term_signal", opt_json(s.opt_i64(4))},
          {"command", parse_or_empty(s.text(5))},
          {"cwd", s.text(6)},
          {"started_at_ns", s.i64(7)},
          {"repeat", cond.value("repeat", 1)},
          {"wall_s", opt_json(s.opt_f64(9))}};
}

json query_defs(const std::string& prefix) { return defs_view(prefix); }

json query(const Db& db, const QueryArgs& a, const Budget& b) {
  if (a.defs) return defs_view(*a.defs);
  if (!a.sql.empty()) return sql_view(db, a.sql, b);
  if (a.run.empty() && a.metric.empty() && a.node.empty() && a.trace.empty() && a.events.empty() && !a.output)
    return runs_view(db, std::min(a.limit, b.max_rows));
  const int64_t run = resolve_run(db, a.run);
  if (!a.trace.empty()) return trace_view(db, run, a.trace);
  if (!a.events.empty()) return events_view(db, run, a.events, b);
  if (!a.node.empty()) {
    json j = node_listing(load_metrics(db, run), a.node, a.sort, std::min(a.top, b.max_rows), &db, run);
    j["view"] = "nodes";
    j["run"] = run;
    return j;
  }
  if (a.output) {
    Stmt s = db.prepare(
        "SELECT stdout_tail, stderr_tail, stdout_bytes, stdout_sha256, stderr_bytes, stderr_sha256 FROM runs WHERE id=?1");
    s.bind(1, run);
    s.step();
    return {{"view", "output"}, {"run", run}, {"stdout", s.text(0)}, {"stderr", s.text(1)},
            {"stdout_bytes", opt_json(s.opt_i64(2))}, {"stdout_sha256", s.null(3) ? json() : json(s.text(3))},
            {"stderr_bytes", opt_json(s.opt_i64(4))}, {"stderr_sha256", s.null(5) ? json() : json(s.text(5))}};
  }
  if (!a.metric.empty()) {
    const auto rows = load_metrics(db, run, a.metric);
    const Index idx(rows);
    double wall = 0;
    for (const auto& r : load_metrics(db, run, "time.wall"))
      if (r.value) wall = *r.value;
    json items = json::array();
    std::size_t n = 0;
    for (const auto& r : rows) {
      if (++n > static_cast<std::size_t>(b.max_rows)) break;
      json it = item(r, idx, wall);
      if (r.status != "ok") {
        it["status"] = r.status;
        it["reason"] = r.reason;
      }
      items.push_back(it);
    }
    return {{"view", "metrics"}, {"run", run}, {"prefix", a.metric}, {"items", items}, {"total", rows.size()}};
  }
  return summary(db, run, b);
}

// ---- text rendering ----
namespace {

std::string fmt_item(const json& it, bool with_group) {
  std::string id = it["metric"].get<std::string>();
  std::string s = with_group ? id : strip_group(id);
  if (it["value"].is_null()) return s + " ?";
  const std::string unit = it["unit"].get<std::string>();
  s += " " + fmt_value(it["value"].get<double>(), unit);
  if (it.contains("error") && it["error"].get<double>() > 0) s += " ±" + fmt_value(it["error"].get<double>(), unit);
  if (it.contains("share")) {
    char b[32];
    std::snprintf(b, sizeof b, "%.3g%%", it["share"].get<double>() * 100);
    s += std::string(" (") + b + " of " + fmt_value(it["capacity"].get<double>(), find_metric(id)->capacity_ref.empty() ? "s" : unit) + ")";
  }
  return s;
}

std::string join_items(const json& items, bool with_group) {
  std::string s, last_node = "run";
  for (const auto& it : items) {
    if (!s.empty()) s += " · ";
    const std::string node = it["node"].get<std::string>();
    if (node != "run" && node != last_node) {
      std::string label = node;  // "gpu:0" -> "gpu0"; full names are in --node/--trace
      label.erase(std::remove(label.begin(), label.end(), ':'), label.end());
      s += label + ": ";
    }
    last_node = node;
    s += fmt_item(it, with_group);
  }
  return s;
}

std::string pct(double x) {
  char b[16];
  std::snprintf(b, sizeof b, "%.0f%%", x * 100);
  return b;
}

std::string cmd_line(const json& cmd) {
  std::string s;
  for (const auto& a : cmd) {
    std::string arg = a.get<std::string>();
    if (s.empty()) arg = arg.substr(arg.rfind('/') + 1);  // basename of argv[0]; full argv in --json/--trace
    s += (s.empty() ? "" : " ") + arg;
  }
  if (s.size() > 100) s = s.substr(0, 97) + "...";
  return s;
}

std::string header_line(const json& r) {
  std::string s = "run " + std::to_string(r["id"].get<int64_t>()) + " " + r["status"].get<std::string>();
  if (!r["exit_code"].is_null()) s += " exit=" + std::to_string(r["exit_code"].get<int64_t>());
  if (!r["term_signal"].is_null()) s += " signal=" + std::to_string(r["term_signal"].get<int64_t>());
  if (!r["wall_s"].is_null()) s += " " + fmt_value(r["wall_s"].get<double>(), "s");
  if (r.value("repeat", 1) > 1) s += " x" + std::to_string(r["repeat"].get<int>());
  if (!r["label"].is_null()) s += " [" + r["label"].get<std::string>() + "]";
  s += " `" + cmd_line(r["command"]) + "`";
  if (r.contains("stdout_bytes") && !r["stdout_bytes"].is_null()) {
    const auto bytes = r["stdout_bytes"].get<int64_t>();
    s += "\nstdout       ";
    if (bytes == 0) {
      s += "empty";
    } else {
      s += std::to_string(bytes) + " B sha256 " + r["stdout_sha256"].get<std::string>().substr(0, 12) + ": ";
      std::string last = r["stdout_last"].get<std::string>();
      std::replace(last.begin(), last.end(), '\n', '|');
      s += last;
    }
  }
  return s;
}

std::string render_nodes(const json& nl, const std::string& indent) {
  std::string s;
  const std::string sort = nl["sort"].get<std::string>();
  const MetricDef* sd = find_metric(sort);
  for (const auto& n : nl["nodes"]) {
    s += indent;
    if (sd && n["metrics"].contains(sort) && !n["metrics"][sort].is_null())
      s += fmt_value(n["metrics"][sort].get<double>(), sd->unit) + "  ";
    s += n["name"].get<std::string>();
    std::string extra;
    for (auto& [k, v] : n["metrics"].items()) {
      if (k == sort || v.is_null()) continue;
      const MetricDef* d = find_metric(k);
      extra += (extra.empty() ? "" : ", ") + strip_group(k) + "=" + fmt_value(v.get<double>(), d ? d->unit : "");
    }
    if (!extra.empty()) s += "  (" + extra + ")";
    s += "\n";
  }
  const auto total = nl["total"].get<std::size_t>();
  if (total > nl["nodes"].size()) s += indent + "... " + std::to_string(total - nl["nodes"].size()) + " more " + nl["kind"].get<std::string>() + " nodes\n";
  return s;
}

}  // namespace

std::string render_query(const json& j) {
  const std::string view = j["view"].get<std::string>();
  std::string s;
  if (view == "runs") {
    for (const auto& r : j["runs"]) {
      s += std::to_string(r["id"].get<int64_t>()) + "  " + r["status"].get<std::string>();
      if (!r["exit_code"].is_null() && r["exit_code"].get<int64_t>() != 0) s += "(" + std::to_string(r["exit_code"].get<int64_t>()) + ")";
      s += "  " + (r["wall_s"].is_null() ? std::string("?") : fmt_value(r["wall_s"].get<double>(), "s"));
      if (!r["label"].is_null()) s += "  [" + r["label"].get<std::string>() + "]";
      s += "  " + cmd_line(r["command"]) + "\n";
    }
    if (s.empty()) s = "no runs yet: wz collect -- <command>\n";
  } else if (view == "summary") {
    s += header_line(j["run"]) + "\n";
    if (j.contains("warnings"))
      for (const auto& w : j["warnings"]) s += "! " + w.get<std::string>() + "\n";
    for (const auto& g : j["groups"]) {
      std::string name = g["group"].get<std::string>();
      if (g.contains("share")) name += " " + pct(g["share"].get<double>());
      else if (g.contains("attribution")) name += " (device-wide, no target use seen)";
      name.resize(std::max<std::size_t>(name.size(), 12), ' ');
      s += name + " " + join_items(g["items"], false) + "\n";
    }
    if (j.contains("hot")) {
      std::string line;
      for (const auto& n : j["hot"]) {
        std::string name = n["name"].get<std::string>();
        if (name.size() > 60) name = name.substr(0, 57) + "...";
        const auto& m = n["metrics"];
        const double r = m.contains("instruction.profile.self_ratio") && !m["instruction.profile.self_ratio"].is_null()
                             ? m["instruction.profile.self_ratio"].get<double>() : 0;
        line += (line.empty() ? "" : " · ") + pct(r) + " " + name;
      }
      const double n = j.value("hot_samples", 0.0);
      if (n > 0 && n < 20) line += " (only " + fmt_num(n) + (n < 1.5 ? " sample)" : " samples)");
      s += "hot          " + line + "\n";
    }
    if (j.contains("gpu_work")) {  // share of the wall time, like hot; the parameter list is one query away
      const double wall = j["run"]["wall_s"].is_null() ? 0 : j["run"]["wall_s"].get<double>();
      std::string line;
      for (const auto& w : j["gpu_work"]) {
        std::string name = w["name"].get<std::string>();
        int depth = 0;
        if (!name.empty() && name.back() == ')')
          for (std::size_t i = name.size(); i-- > 0;) {
            depth += name[i] == ')' ? 1 : name[i] == '(' ? -1 : 0;
            if (depth == 0) {
              if (i > 0) name.resize(i);
              break;
            }
          }
        if (name.size() > 50) name = name.substr(0, 47) + "...";
        const double t = w["time_s"].get<double>();
        line += (line.empty() ? "" : " · ") + (wall > 0 ? pct(t / wall) : fmt_value(t, "s")) + " " + name;
        if (w.contains("count")) line += " x" + fmt_num(w["count"].get<double>());
      }
      s += "kernels      " + line + "\n";
    }
    if (j.contains("expanded")) {
      const auto& e = j["expanded"];
      s += "> " + e["group"].get<std::string>() + " expanded (largest share: " + pct(e["share"].get<double>()) + " " +
           strip_group(e["share_metric"].get<std::string>()) + "): " + join_items(e["items"], false) + "\n";
      if (e.contains("nodes")) s += "  top " + e["nodes"]["kind"].get<std::string>() + ":\n" + render_nodes(e["nodes"], "    ");
    }
    for (const auto& u : j["unknown"]) {
      std::string ids;
      if (u["metrics"].size() > 4) {  // many ids, one reason: count per group, details via --metric
        std::map<std::string, int> per;
        for (const auto& m : u["metrics"]) ++per[std::string(group_of(m.get<std::string>()))];
        for (auto& [g, n] : per) ids += (ids.empty() ? "" : " ") + g + "(" + std::to_string(n) + ")";
      } else {
        for (const auto& m : u["metrics"]) ids += (ids.empty() ? "" : ",") + m.get<std::string>();
      }
      s += "? " + ids + " " + u["status"].get<std::string>() + ": " + u["reason"].get<std::string>();
      if (u.contains("via")) s += " -> " + u["via"].get<std::string>();
      if (u.contains("needs")) s += " (needs " + u["needs"].get<std::string>() + ")";
      s += "\n";
    }
    if (!j["off"].empty()) {
      std::string names;
      for (const auto& o : j["off"]) names += (names.empty() ? "" : ",") + o.get<std::string>();
      s += "off: " + names + " (deeper: --deep=" + names + ")\n";
    }
  } else if (view == "metrics") {
    for (const auto& it : j["items"]) {
      s += (it["node"] == "run" ? std::string() : it.value("node_name", it["node"].get<std::string>()) + ": ") + fmt_item(it, true);
      if (it.contains("samples")) s += " n=" + std::to_string(it["samples"].get<int64_t>());
      if (it.contains("status")) s += " [" + it["status"].get<std::string>() + ": " + it["reason"].get<std::string>() + "]";
      else if (it.contains("note")) s += " [" + it["note"].get<std::string>() + "]";
      s += "\n";
    }
    if (j["items"].empty()) s = "no metrics match '" + j["prefix"].get<std::string>() + "'\n";
  } else if (view == "nodes") {
    if (j.contains("reason")) s += "no " + j["kind"].get<std::string>() + " nodes: " + j["reason"].get<std::string>() + "\n";
    else s += j["kind"].get<std::string>() + " nodes by " + j["sort"].get<std::string>() + ":\n" + render_nodes(j, "  ");
  } else if (view == "trace") {
    const auto& d = j["definition"];
    s += d["id"].get<std::string>() + " v" + std::to_string(d["version"].get<int>()) + ": " + d["unit"].get<std::string>() + ", " +
         d["type"].get<std::string>() + "/" + d["agg"].get<std::string>() + ", " + d["fidelity"].get<std::string>() +
         ", source=" + d["source"].get<std::string>() + ", scope=" + d["scope"].get<std::string>() +
         ", better=" + d["direction"].get<std::string>() + "\n";
    if (!d["limitations"].get<std::string>().empty()) s += "  limits: " + d["limitations"].get<std::string>() + "\n";
    for (const auto& o : j["observations"]) {
      s += "  " + o["node"].get<std::string>() + " ";
      s += o["value"].is_null() ? o["status"].get<std::string>() + ": " + o["reason"].get<std::string>()
                                : fmt_value(o["value"].get<double>(), d["unit"].get<std::string>()) +
                                      (o["error"].is_null() ? "" : " ±" + fmt_value(o["error"].get<double>(), d["unit"].get<std::string>())) +
                                      " n=" + std::to_string(o["samples"].get<int64_t>()) +
                                      (o["reason"].get<std::string>().empty() ? "" : " (" + o["reason"].get<std::string>() + ")");
      s += "\n";
    }
    for (const auto& r : j["relations"])
      s += "  " + r["src"].get<std::string>() + " -" + r["kind"].get<std::string>() + "-> " + r["dst"].get<std::string>() + "\n";
    for (auto& [k, v] : j["events"].items()) s += "  events " + k + ": " + std::to_string(v.get<int64_t>()) + "\n";
    const auto& c = j["context"];
    s += "  clock ±" + std::to_string(c["clock_error_ns"].get<int64_t>()) + " ns, interval " +
         std::to_string(c["interval_ms"].get<int>()) + " ms, repeat " + std::to_string(c["repeat"].get<int>()) +
         ", user-space counters\n";
  } else if (view == "events") {
    for (const auto& se : j["series"]) {
      s += se["node"].get<std::string>() + " " + j["name"].get<std::string>() + " n=" + std::to_string(se["count"].get<int64_t>()) +
           " min=" + fmt_num(se["min"].get<double>()) + " max=" + fmt_num(se["max"].get<double>()) +
           " mean=" + fmt_num(se["mean"].get<double>()) + "\n  t(s):value ";
      for (const auto& p : se["points"]) {
        char b[48];
        std::snprintf(b, sizeof b, "%.2f:%s ", p[0].get<double>(), fmt_num(p[1].get<double>()).c_str());
        s += b;
      }
      s += "\n";
    }
    if (j["spans"].get<int64_t>() > 0) {
      s += "spans: " + std::to_string(j["spans"].get<int64_t>()) + "\n";
      for (const auto& t : j["span_top"])
        s += "  " + fmt_value(t["total_s"].get<double>(), "s") + " x" + std::to_string(t["count"].get<int64_t>()) + "  " +
             t["name"].get<std::string>() + "\n";
    }
    if (s.empty()) s = "no events named '" + j["name"].get<std::string>() + "'\n";
  } else if (view == "sql") {
    std::string line;
    for (const auto& c : j["columns"]) line += (line.empty() ? "" : "\t") + c.get<std::string>();
    s += line + "\n";
    for (const auto& r : j["rows"]) {
      line.clear();
      bool first = true;
      for (const auto& v : r) {
        if (!first) line += "\t";
        first = false;
        if (v.is_null()) line += "NULL";
        else if (v.is_string()) line += v.get<std::string>();
        else if (v.is_number_integer()) line += std::to_string(v.get<int64_t>());
        else {
          char b[32];
          std::snprintf(b, sizeof b, "%.6g", v.get<double>());
          line += b;
        }
      }
      s += line + "\n";
    }
    if (j["truncated"].get<bool>()) s += "... more rows (row budget reached; add LIMIT/WHERE)\n";
  } else if (view == "defs") {
    for (const auto& d : j["defs"]) {
      s += d["id"].get<std::string>() + " [" + d["unit"].get<std::string>() + "] " + d["type"].get<std::string>() + "/" +
           d["agg"].get<std::string>() + " " + d["fidelity"].get<std::string>() + " better=" + d["dir"].get<std::string>() +
           " src=" + d["source"].get<std::string>();
      if (!d["capacity"].get<std::string>().empty()) s += " cap=" + d["capacity"].get<std::string>();
      if (!d["limitations"].get<std::string>().empty()) s += " | " + d["limitations"].get<std::string>();
      s += "\n";
    }
  } else if (view == "output") {
    for (const char* stream : {"stdout", "stderr"}) {
      const std::string k(stream);
      const std::string text = j[k].get<std::string>();
      std::string head = "--- " + k;
      if (j.value(k + "_bytes", json()).is_null()) {
        head += " (tail; full size unknown)";
      } else {
        const auto bytes = j[k + "_bytes"].get<int64_t>();
        const bool whole = text.rfind("...", 0) != 0;  // tails of truncated output start with "..."
        head += std::string(whole ? " (complete, " : " (tail of ") + std::to_string(bytes) + " B, sha256 " +
                j[k + "_sha256"].get<std::string>().substr(0, 12) + ")";
      }
      s += head + "\n" + text;
      if (s.back() != '\n') s += "\n";
    }
  }
  return s;
}

}  // namespace wz
