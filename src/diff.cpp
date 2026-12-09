// diff: compare two runs metric by metric; classify by each metric's Direction,
// report trade-offs, regressions and any observation-state changes explicitly.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

#include "json_compare.hpp"
#include "metrics.hpp"
#include "ops.hpp"
#include "stats.hpp"

namespace wz {
namespace {

struct Key {
  std::string kind, key, metric;
  auto operator<=>(const Key&) const = default;
};

// Below these magnitudes a single-run change is noise (use --repeat to resolve finer differences).
double floor_for(const MetricDef& d) {
  if (d.unit == "bytes") return 64 * 1024.0;
  if (d.unit == "s") return 5e-3;
  if (d.unit == "count" && d.source == "rusage") return 10;  // scheduler/fault counts jitter; kernel counts do not
  return 0;
}

std::string short_cmd(const json& cmd) {
  std::string s;
  for (const auto& a : cmd) {
    std::string arg = a.get<std::string>();
    if (s.empty()) arg = arg.substr(arg.rfind('/') + 1);  // basename of argv[0]
    s += (s.empty() ? "" : " ") + arg;
  }
  return s.size() > 60 ? s.substr(0, 57) + "..." : s;
}

json context_diff(const Db& db, int64_t a, int64_t b) {
  auto load = [&](int64_t id) {
    Stmt s = db.prepare("SELECT command, env, conditions FROM runs WHERE id=?1");
    s.bind(1, id);
    s.step();
    auto p = [](const std::string& t) {
      auto j = json::parse(t, nullptr, false);
      return j.is_discarded() ? json::object() : j;
    };
    return std::array<json, 3>{p(s.text(0)), p(s.text(1)), p(s.text(2))};
  };
  const auto ra = load(a), rb = load(b);
  json out = json::array();
  if (ra[0] != rb[0]) out.push_back("command differs");
  for (const char* k : {"host", "os", "cpu", "gpus", "nvidia_driver", "wz_version", "virt", "cuda_visible_devices", "cuda_device_order"})
    if (ra[1].value(k, json()) != rb[1].value(k, json())) out.push_back(std::string("env.") + k + " differs");
  if (ra[1].contains("gpu_uuids") && rb[1].contains("gpu_uuids") && ra[1]["gpu_uuids"] != rb[1]["gpu_uuids"])
    out.push_back("env.gpu_uuids differs: other cards, or another order");
  for (const char* k : {"interval_ms", "collectors"})
    if (ra[2].value(k, json()) != rb[2].value(k, json())) out.push_back(std::string("conditions.") + k + " differs");
  auto sampling = [](const json& c) {  // runs before 0.4.0 were timed while sampling
    const bool on = c.contains("collectors") && c["collectors"].is_object() && c["collectors"].value("profile", false);
    return c.value("sampling", std::string(on ? "timed" : "off"));
  };
  if (sampling(ra[2]) != sampling(rb[2])) out.push_back("conditions.sampling differs: one was timed while sampling hot functions");
  // A baseline taken while another program had the GPU makes any later run look faster (or slower).
  if (const std::string oa = other_gpu_processes(db, a), ob = other_gpu_processes(db, b); oa.empty() != ob.empty())
    out.push_back("other programs used the GPU in run " + std::to_string(oa.empty() ? b : a) + " only (" +
                  (oa.empty() ? ob : oa) + "): the difference can be theirs");
  return out;
}

// Whole-output equality from the stored digests (schema v2). Unknown when either side has none.
json output_diff(const Db& db, int64_t a, int64_t b) {
  auto load = [&](int64_t id) {
    Stmt s = db.prepare("SELECT stdout_bytes, stdout_sha256, stderr_bytes, stderr_sha256, "
                        "json_extract(conditions, '$.output_compared') FROM runs WHERE id=?1");
    s.bind(1, id);
    s.step();
    return std::array<json, 5>{opt_json(s.opt_i64(0)), s.null(1) ? json() : json(s.text(1)), opt_json(s.opt_i64(2)),
                               s.null(3) ? json() : json(s.text(3)), s.null(4) ? json() : json::parse(s.text(4))};
  };
  const auto x = load(a), y = load(b);
  json out = json::object();
  for (int i : {0, 2}) {
    const char* stream = i == 0 ? "stdout" : "stderr";
    std::string state = "unknown";
    if (!x[i + 1].is_null() && !y[i + 1].is_null()) state = x[i + 1] == y[i + 1] ? "identical" : "differs";
    out[stream] = {{"state", state}, {"a_bytes", x[i]}, {"b_bytes", y[i]}, {"a_sha256", x[i + 1]}, {"b_sha256", y[i + 1]}};
    if (x[4].is_null() && y[4].is_null()) continue;  // --ignore-output: comparable only if both runs ignored the same text
    out[stream]["ignoring"] = (y[4].is_null() ? x : y)[4]["ignore"];
    const bool both = !x[4].is_null() && !y[4].is_null() && x[4]["ignore"] == y[4]["ignore"];
    out[stream]["state_ignoring"] = !both ? "unknown" : x[4][stream] == y[4][stream] ? "identical" : "differs";
  }
  return out;
}

json result_diff(const Db& db, int64_t a, int64_t b, double rtol, double atol) {
  auto load = [&](int64_t id) {
    Stmt s = db.prepare("SELECT json_extract(conditions, '$.results') FROM runs WHERE id=?1");
    s.bind(1, id);
    std::map<std::string, json> out;
    if (s.step() && !s.null(0))
      if (json all = json::parse(s.text(0), nullptr, false); all.is_array())
        for (const auto& r : all) out[r.value("path", "")] = r;
    return out;
  };
  const auto x = load(a), y = load(b);
  std::set<std::string> paths;
  for (const auto& [p, r] : x) paths.insert(p);
  for (const auto& [p, r] : y) paths.insert(p);
  json out = json::array();
  for (const auto& p : paths) {
    json d = {{"path", p}, {"state", "unknown"}, {"rtol", rtol}, {"atol", atol}};
    const auto ix = x.find(p), iy = y.find(p);
    if (ix == x.end() || iy == y.end()) d["why"] = "not captured in one of the runs (--result)";
    else if (const json &ra = ix->second, &rb = iy->second; !ra["written"].get<bool>() || !rb["written"].get<bool>())
      d["why"] = "not written by one of the runs";
    else if (ra["sha256"] == rb["sha256"]) d["state"] = "identical";
    else if (ra["json"].is_null() || rb["json"].is_null()) {
      d["state"] = "differs";
      d["why"] = ra["json"].is_null() ? ra["why_not_json"] : rb["why_not_json"];
    } else {
      JsonComparison c;
      compare_json(ra["json"], rb["json"], rtol, atol, c);
      d["state"] = c.different ? "differs" : "equal";
      d["values"] = c.values;
      d["different"] = c.different;
      d["largest"] = c.largest;
      d["largest_at"] = c.largest_at;
      for (const auto& e : c.examples) d["examples"].push_back({{"path", e.path}, {"a", e.a}, {"b", e.b}, {"only_in", e.only_in}});
    }
    if (ix != x.end() && iy != y.end()) {
      d["a_bytes"] = ix->second["bytes"];
      d["b_bytes"] = iy->second["bytes"];
      d["sha256"] = iy->second["sha256"];
    }
    out.push_back(std::move(d));
  }
  return out;
}

}  // namespace

// A device is the card, not its position: "gpu:0" of two runs can be different cards. Rows of b get the key their card has in a.
static std::vector<MetricRow> same_cards(const Db& db, int64_t a, int64_t b, std::vector<MetricRow> rows) {
  auto uuids = [&](int64_t run) {
    Stmt s = db.prepare("SELECT key, json_extract(attrs, '$.uuid') FROM nodes WHERE run_id=?1 AND kind='device'");
    s.bind(1, run);
    std::map<std::string, std::string> out;
    while (s.step())
      if (!s.null(1) && !s.text(1).empty()) out[s.text(0)] = s.text(1);
    return out;
  };
  const auto ua = uuids(a), ub = uuids(b);
  for (auto& r : rows) {
    const auto u = ub.find(r.node_key);
    if (r.node_kind != "device" || u == ub.end() || ua.empty()) continue;
    const auto here = std::find_if(ua.begin(), ua.end(), [&](const auto& x) { return x.second == u->second; });
    if (here != ua.end()) r.node_key = here->first;
    else if (ua.count(r.node_key)) r.node_key += " (another card)";  // never compared
  }
  return rows;
}

json diff(const Db& db, const DiffArgs& args, const Budget& budget) {
  const int64_t ra = resolve_run(db, args.a), rb = resolve_run(db, args.b);
  const auto rows_a = load_metrics(db, ra), rows_b = same_cards(db, ra, rb, load_metrics(db, rb));
  auto wanted = [&](const MetricRow& r) {
    return args.node.empty() ? (r.node_kind == "run" || r.node_kind == "device") : r.node_kind == args.node;
  };
  std::map<Key, const MetricRow*> A, B;
  for (const auto& r : rows_a)
    if (wanted(r)) A[{r.node_kind, r.node_key, r.metric}] = &r;
  for (const auto& r : rows_b)
    if (wanted(r)) B[{r.node_kind, r.node_key, r.metric}] = &r;
  std::set<Key> keys;
  for (auto& [k, v] : A) keys.insert(k);
  for (auto& [k, v] : B) keys.insert(k);

  const bool gpu_attributed = target_uses_gpu(rows_a) || target_uses_gpu(rows_b);
  const Samples samples_a = load_samples(db, ra), samples_b = load_samples(db, rb);
  std::map<std::string, json> by_metric;  // deciding metrics, kept even when unchanged
  json changes = json::array(), unknown = json::array(), missing = json::array();
  int better = 0, worse = 0, unchanged = 0, listed = 0, too_few = 0;
  for (const Key& k : keys) {
    const MetricDef* d = find_metric(k.metric);
    if (!d) continue;
    auto ia = A.find(k), ib = B.find(k);
    const MetricRow* a = ia == A.end() ? nullptr : ia->second;
    const MetricRow* b = ib == B.end() ? nullptr : ib->second;
    const std::string node = k.kind == "run" ? "run" : k.key;
    const std::string node_name = a ? a->node_name : b->node_name;
    if (!a || !b) {
      if (!args.node.empty() && (a ? a->value : b->value)) {
        missing.push_back({{"metric", k.metric}, {"node", node}, {"node_name", node_name},
                           {"only_in", a ? "a" : "b"}, {"value", opt_json(a ? a->value : b->value)}, {"unit", d->unit}});
      }
      continue;
    }
    if (a->status != "ok" || b->status != "ok") {
      if (a->status != b->status && a->status != "not_collected" && b->status != "not_collected")
        unknown.push_back({{"metric", k.metric}, {"node", node}, {"a", a->status}, {"b", b->status},
                           {"reason", a->status != "ok" ? a->reason : b->reason}});
      continue;
    }
    const bool decides = args.node.empty() && k.kind == "run" &&
                         std::find(std::begin(kDeciding), std::end(kDeciding), k.metric) != std::end(kDeciding);
    const auto xa = samples_a.find(k.metric), xb = samples_b.find(k.metric);
    const bool sampled = decides && xa != samples_a.end() && xb != samples_b.end();
    const Evidence e = sampled ? compare(xa->second, xb->second, args.threshold) : Evidence{};
    const double va = sampled ? e.a : *a->value, vb = sampled ? e.b : *b->value, delta = vb - va;
    const std::optional<double> rel = va != 0 ? std::optional(delta / std::fabs(va)) : std::nullopt;
    const double sigma = sampled ? 0 : std::sqrt(std::pow(a->error.value_or(0), 2) + std::pow(b->error.value_or(0), 2));
    const bool floor_ok = std::max(std::fabs(va), std::fabs(vb)) >= floor_for(*d);
    const bool significant = floor_ok && (sampled ? e.clear
                                                  : std::fabs(delta) > 2 * sigma &&
                                                        (rel ? std::fabs(*rel) >= args.threshold : delta != 0));
    std::string cls = sampled && floor_ok && !e.possible ? "few" : "unchanged";
    if (significant) {
      // Metrics not attributable to the target (system-wide, unused GPU): reported, never part of the verdict.
      if (d->dir == Direction::None || d->type == Type::Info || d->scope == "system" ||
          (d->scope == "device" && !gpu_attributed))
        cls = "changed";
      else cls = ((delta < 0) == (d->dir == Direction::Lower)) ? "better" : "worse";
    }
    if (cls == "better" || cls == "worse") ++(!decides ? listed : cls == "better" ? better : worse);
    if (cls == "unchanged") ++unchanged;
    if (cls == "few") ++too_few;
    json c = {{"metric", k.metric}, {"node", node}, {"unit", d->unit}, {"a", va}, {"b", vb}, {"delta", delta},
              {"rel", opt_json(rel)}, {"class", cls}, {"decides", decides}};
    if (sampled) {
      c["p"] = e.p;
      c["n"] = {xa->second.size(), xb->second.size()};
    }
    if (node != "run") c["node_name"] = node_name;
    if (sigma > 0) c["sigma"] = sigma;
    if (decides && (va != 0 || vb != 0)) by_metric[k.metric] = c;
    if (significant || args.all) changes.push_back(c);
  }
  json headline = json::array();
  for (auto h : kDeciding)
    if (auto it = by_metric.find(std::string(h)); it != by_metric.end()) headline.push_back(it->second);
  auto rank = [](const json& c) {
    const std::string cls = c["class"];
    return (c["decides"].get<bool>() ? 0 : 10) + (cls == "worse" ? 0 : cls == "better" ? 1 : cls == "changed" ? 2 : 3);
  };
  std::stable_sort(changes.begin(), changes.end(), [&](const json& x, const json& y) {
    if (rank(x) != rank(y)) return rank(x) < rank(y);
    auto mag = [](const json& c) { return c["rel"].is_null() ? 1e300 : std::fabs(c["rel"].get<double>()); };
    return mag(x) > mag(y);
  });
  const auto limit = static_cast<std::size_t>(std::min(args.node.empty() ? budget.max_rows : args.top, budget.max_rows));
  const std::size_t total = changes.size();
  if (changes.size() > limit) changes.erase(changes.begin() + static_cast<std::ptrdiff_t>(limit), changes.end());
  std::string verdict = better && worse ? "trade-off" : worse ? "regression" : better ? "improvement"
                        : too_few       ? "too few repetitions" : "no significant change";
  return {{"view", "diff"},          {"a", run_header(db, ra)}, {"b", run_header(db, rb)},
          {"node_kind", args.node},  {"threshold", args.threshold}, {"changes", changes},
          {"headline", headline},    {"changes_total", total},  {"better", better},        {"worse", worse},
          {"unchanged", unchanged},  {"listed", listed},        {"unknown", unknown},      {"missing", missing},
          {"verdict", verdict},      {"context", context_diff(db, ra, rb)}, {"output", output_diff(db, ra, rb)},
          {"results", result_diff(db, ra, rb, args.rtol, args.atol)}};
}

std::string render_change(const json& c) {
  std::string s = c["class"] == "unchanged" ? (c.contains("p") ? "~" : "same") : c["class"].get<std::string>();
  if (!c["decides"].get<bool>() && (s == "better" || s == "worse")) s += "*";  // listed, does not decide
  s.resize(8, ' ');
  if (c.contains("node_name")) {  // device "gpu:0" -> "gpu0"; other nodes by name
    std::string n = c["node"].get<std::string>();
    if (n.rfind("gpu:", 0) == 0) n.erase(3, 1);
    else n = c["node_name"].get<std::string>();
    s += n + ": ";
  }
  const std::string unit = c["unit"];
  s += c["metric"].get<std::string>() + " " + fmt_value(c["a"].get<double>(), unit) + " -> " +
       fmt_value(c["b"].get<double>(), unit);
  char b[48];
  if (c["rel"].is_null()) std::snprintf(b, sizeof b, " (from 0)");
  else std::snprintf(b, sizeof b, " (%+.3g%%)", c["rel"].get<double>() * 100);
  s += b;
  if (c.contains("sigma")) s += " ±" + fmt_value(c["sigma"].get<double>(), unit);
  if (c.contains("p")) {
    const double p = c["p"].get<double>();  // never "p=0.000": the test gives a probability, not a certainty
    if (p < 0.001) std::snprintf(b, sizeof b, " p<0.001");
    else std::snprintf(b, sizeof b, " p=%.3f", p);
    s += b;
    std::snprintf(b, sizeof b, " n=%d+%d", c["n"][0].get<int>(), c["n"][1].get<int>());
    s += b;
  }
  return s + "\n";
}

std::string render_diff(const json& j) {
  auto cmd = [](const json& h) { return short_cmd(h["command"]); };
  auto run_name = [&](const json& h) {
    return std::to_string(h["id"].get<int64_t>()) + (h["label"].is_null() ? "" : "[" + h["label"].get<std::string>() + "]");
  };
  std::string s = "diff " + run_name(j["a"]) + " -> " + run_name(j["b"]);
  if (j["a"]["command"] != j["b"]["command"]) s += "  `" + cmd(j["a"]) + "` -> `" + cmd(j["b"]) + "`";
  s += "\n";
  for (const auto& c : j["changes"]) s += render_change(c);
  if (j["changes_total"].get<std::size_t>() > j["changes"].size())
    s += "... " + std::to_string(j["changes_total"].get<std::size_t>() - j["changes"].size()) + " more changes\n";
  for (const auto& m : j["missing"])
    s += std::string(m["only_in"] == "a" ? "gone    " : "new     ") + m["node_name"].get<std::string>() + ": " +
         m["metric"].get<std::string>() + " " + fmt_value(m["value"].get<double>(), m["unit"].get<std::string>()) + "\n";
  char t[32];
  bool by_test = false;  // deciding metrics compared by repetitions use asv's factor
  for (const auto& h : j["headline"]) by_test = by_test || h.contains("p");
  std::snprintf(t, sizeof t, "%.3g", (by_test ? std::max(j["threshold"].get<double>(), kFactor - 1) : j["threshold"].get<double>()) * 100);
  s += "verdict: " + j["verdict"].get<std::string>() + " (" + std::to_string(j["better"].get<int>()) + " better, " +
       std::to_string(j["worse"].get<int>()) + " worse of " + std::to_string(j["headline"].size()) +
       " that decide, by at least " + t + "%; " + std::to_string(j["listed"].get<int>()) + " other changes* listed)";
  if (j["verdict"] == "too few repetitions") s += " -> --repeat auto on both";
  s += "\n";
  // Observation-state changes, grouped by (a, b, reason); many ids collapse to per-group counts.
  std::map<std::tuple<std::string, std::string, std::string>, std::vector<std::string>> states;
  for (const auto& u : j["unknown"])
    states[{u["a"].get<std::string>(), u["b"].get<std::string>(), u["reason"].get<std::string>()}].push_back(u["metric"]);
  for (const auto& [k, ids] : states) {
    std::string list;
    if (ids.size() > 3) {
      std::map<std::string, int> per;
      for (const auto& id : ids) ++per[std::string(group_of(id))];
      for (const auto& [g, n] : per) list += (list.empty() ? "" : " ") + g + "(" + std::to_string(n) + ")";
    } else {
      for (const auto& id : ids) list += (list.empty() ? "" : ",") + id;
    }
    s += "? " + list + " " + std::get<0>(k) + " -> " + std::get<1>(k) + ": " + std::get<2>(k) + "\n";
  }
  if (!j["context"].empty()) {
    std::string c;
    for (const auto& x : j["context"]) c += (c.empty() ? "" : "; ") + x.get<std::string>();
    s += "context: " + c + "\n";
  }
  if (j.contains("output")) {  // stdout always; stderr only when it is not identical
    for (const char* stream : {"stdout", "stderr"}) {
      const auto& o = j["output"][stream];
      const std::string st = o["state"];
      if (std::string(stream) == "stderr" && st == "identical") continue;
      s += std::string(stream) + ": " + st;
      if (st == "identical")
        s += " (" + std::to_string(o["a_bytes"].get<int64_t>()) + " B, sha256 " + o["a_sha256"].get<std::string>().substr(0, 12) + ")";
      else if (st == "differs") {
        s += " (" + std::to_string(o["a_bytes"].get<int64_t>()) + " B -> " + std::to_string(o["b_bytes"].get<int64_t>()) + " B)";
        if (o.contains("ignoring"))
          s += "; without '" + o["ignoring"].get<std::string>() + "': " +
               (o["state_ignoring"] == "unknown" ? "unknown, not ignored in both runs" : o["state_ignoring"].get<std::string>());
      } else
        s += " (no full-output digest for one of the runs)";
      s += "\n";
    }
  }
  if (j.contains("results"))
    for (const auto& r : j["results"]) {
      const std::string st = r["state"];
      s += "result " + r["path"].get<std::string>() + ": " + st;
      auto tolerance = [&] {
        return "within rtol " + fmt_num(r["rtol"].get<double>()) + ", atol " + fmt_num(r["atol"].get<double>());
      };
      auto show = [](const json& v) {
        std::string text = v.dump(-1, ' ', false, json::error_handler_t::replace);
        return text.size() > 40 ? text.substr(0, 37) + "..." : text;
      };
      if (st == "identical") s += " (" + std::to_string(r["a_bytes"].get<int64_t>()) + " B, sha256 " + r["sha256"].get<std::string>().substr(0, 12) + ")";
      else if (st == "equal") {
        s += " (" + std::to_string(r["values"].get<std::size_t>()) + " values, " + tolerance();
        if (r["largest"].get<double>() > 0) s += ", largest difference " + fmt_num(r["largest"].get<double>()) + " at " + r["largest_at"].get<std::string>();
        s += ")";
      } else if (st == "differs" && r.contains("different")) {
        s += " (" + std::to_string(r["different"].get<std::size_t>()) + " of " + std::to_string(r["values"].get<std::size_t>()) + " values, " + tolerance();
        for (const auto& e : r["examples"])
          s += "; " + e["path"].get<std::string>() + " " +
               (e["only_in"] == "b" ? "new " + show(e["b"]) : e["only_in"] == "a" ? "gone " + show(e["a"]) : show(e["a"]) + " -> " + show(e["b"]));
        s += ")";
      } else if (st == "differs")
        s += " (" + std::to_string(r["a_bytes"].get<int64_t>()) + " B -> " + std::to_string(r["b_bytes"].get<int64_t>()) + " B; " + r["why"].get<std::string>() + ")";
      else s += " (" + r["why"].get<std::string>() + ")";
      s += "\n";
    }
  return s;
}

}  // namespace wz
