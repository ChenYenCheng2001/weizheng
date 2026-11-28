// collect: run the target under the native collectors, then persist one run.

#ifdef __linux__
#include <dirent.h>
#include <signal.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <climits>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <stdexcept>

#include "clock.hpp"
#include "metrics.hpp"
#include "ops.hpp"
#include "types.hpp"
#ifdef __linux__
#include "collectors/collector.hpp"
#include "target.hpp"
extern char** environ;
#else
#include "native_run.hpp"
#endif

namespace wz {

std::atomic<bool> g_interrupted{false};

namespace fs = std::filesystem;

#ifdef __linux__
std::vector<CollectorPtr> make_collectors() {
  std::vector<CollectorPtr> v;
  v.push_back(make_cpu_collector());
  v.push_back(make_memory_collector());
  v.push_back(make_gpu_collector());
  v.push_back(make_io_collector());
  v.push_back(make_network_collector());
  v.push_back(make_energy_collector());
  v.push_back(make_os_collector());
  v.push_back(make_instruction_collector());
  v.push_back(make_profile_collector());
  v.push_back(make_alloc_collector());
  v.push_back(make_cuda_collector());
  return v;
}
#endif

namespace {

#ifdef __linux__
std::string probe_lib_dir() {
  if (const char* p = std::getenv("WZ_PROBE_PATH"); p && *p) return p;
  std::error_code ec;
  const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
  if (ec) return {};
  const fs::path dir = exe.parent_path();
  for (const fs::path& cand : {dir / "../lib/wz", dir / "lib/wz", dir})
    if (fs::exists(cand / "libwz_alloc.so", ec) || fs::exists(cand / "libwz_cuda.so", ec))
      return fs::weakly_canonical(cand, ec).string();
  return (dir / "../lib/wz").lexically_normal().string();
}

// ---- process tree ----
bool children_files_supported() {
  static const bool ok = fs::exists("/proc/self/task/" + std::to_string(gettid()) + "/children");
  return ok;
}

std::vector<pid_t> children_of(pid_t pid) {
  std::vector<pid_t> out;
  const std::string task = "/proc/" + std::to_string(pid) + "/task";
  DIR* d = opendir(task.c_str());
  if (!d) return out;
  while (dirent* e = readdir(d)) {
    if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
    if (auto s = read_file(task + "/" + e->d_name + "/children")) {
      std::istringstream in(*s);
      for (pid_t c; in >> c;) out.push_back(c);
    }
  }
  closedir(d);
  return out;
}

std::multimap<pid_t, pid_t> scan_ppids() {
  std::multimap<pid_t, pid_t> by_parent;
  DIR* d = opendir("/proc");
  if (!d) return by_parent;
  while (dirent* e = readdir(d)) {
    if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
    const pid_t pid = std::atoi(e->d_name);
    if (auto st = read_stat(pid)) by_parent.emplace(st->ppid, pid);
  }
  closedir(d);
  return by_parent;
}

// Live descendants of root. In the final pass the root is a zombie whose children were
// reparented, so previously known descendants that are still alive are carried over.
void refresh_tree(Context& ctx) {
  std::vector<Proc> next;
  std::set<pid_t> seen;
  std::vector<pid_t> todo{ctx.root};
  if (ctx.final)
    for (std::size_t i = 1; i < ctx.tree.size(); ++i) todo.push_back(ctx.tree[i].pid);
  const bool fast = children_files_supported();
  std::multimap<pid_t, pid_t> ppids;
  if (!fast) ppids = scan_ppids();
  while (!todo.empty()) {
    const pid_t p = todo.back();
    todo.pop_back();
    if (!seen.insert(p).second) continue;
    auto st = read_stat(p);
    if (!st) continue;
    const Proc proc{p, st->start_ticks};
    if (p != ctx.root) {
      const auto old = std::find_if(ctx.tree.begin(), ctx.tree.end(), [&](const Proc& q) { return q.pid == p; });
      if (ctx.final && old != ctx.tree.end() && old->start_ticks != proc.start_ticks) continue;  // pid reused
    }
    next.push_back(proc);
    if (fast) {
      for (pid_t c : children_of(p)) todo.push_back(c);
    } else {
      auto [b, e] = ppids.equal_range(p);
      for (auto it = b; it != e; ++it) todo.push_back(it->second);
    }
  }
  std::stable_partition(next.begin(), next.end(), [&](const Proc& q) { return q.pid == ctx.root; });
  if (next.empty() || next.front().pid != ctx.root) next.insert(next.begin(), Proc{ctx.root, 0});
  ctx.tree = std::move(next);
}

std::string make_temp_dir() {
  const char* base = std::getenv("TMPDIR");
  std::string tmpl = std::string(base && *base ? base : "/tmp") + "/wz-XXXXXX";
  if (!mkdtemp(tmpl.data())) throw std::runtime_error("mkdtemp failed");
  return tmpl;
}
#endif

std::string sanitize_utf8(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (std::size_t i = 0; i < s.size();) {
    const auto c = static_cast<unsigned char>(s[i]);
    const std::size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    bool ok = n > 0 && i + n <= s.size();
    for (std::size_t k = 1; ok && k < n; ++k) ok = (static_cast<unsigned char>(s[i + k]) >> 6) == 2;
    if (ok && (c >= 0x20 || c == '\n' || c == '\t' || n > 1)) {
      out.append(s.substr(i, n));
      i += n;
    } else {
      out += '?';
      ++i;
    }
  }
  return out;
}

std::string tail_of(const fs::path& path, std::size_t max) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  const auto size = in.tellg();
  if (size <= 0) return {};
  const auto kept = std::min(static_cast<std::streamoff>(size), static_cast<std::streamoff>(max));
  in.seekg(-kept, std::ios::end);
  std::string tail(static_cast<std::size_t>(kept), '\0');
  in.read(tail.data(), static_cast<std::streamsize>(kept));
  tail.resize(static_cast<std::size_t>(in.gcount()));
  return (size > kept ? "..." : "") + sanitize_utf8(tail);
}

// ---- one repetition ----
struct Rep {
  Output out;
  std::string status = "ok";
  std::optional<int> exit_code, term_signal;
  int64_t t0 = 0, wall_ns = 0;
  std::string stdout_tail, stderr_tail, error;
};

bool is_on(std::string_view name, bool deep, const CollectArgs& a) {
  auto has = [](const std::vector<std::string>& v, std::string_view n) {
    return std::find(v.begin(), v.end(), n) != v.end();
  };
  if (deep) return has(a.deep, name) || has(a.deep, "all");
  return a.only.empty() || has(a.only, name);
}

#ifdef __linux__
json collector_settings(const CollectArgs& a) {
  json settings = json::object();
  for (auto& c : make_collectors()) settings[std::string(c->name())] = is_on(c->name(), c->deep(), a);
  return settings;
}

Rep run_once(const CollectArgs& a, const Budget& b, double timeout_s, int64_t interval_ns, json* env) {
  Rep rep;
  auto all = make_collectors();
  std::vector<Collector*> on;
  for (auto& c : all)
    if (is_on(c->name(), c->deep(), a)) on.push_back(c.get());

  Context ctx;
  ctx.interval_ns = interval_ns;
  ctx.probe_lib_dir = probe_lib_dir();
  ctx.max_nodes = b.max_nodes_per_kind;
  ctx.probe_dir = make_temp_dir();
  struct Cleanup {
    std::string dir;
    ~Cleanup() {
      std::error_code ec;
      fs::remove_all(dir, ec);
    }
  } cleanup{ctx.probe_dir};

  std::vector<std::string> envv;
  for (char** e = environ; e && *e; ++e) envv.emplace_back(*e);
  for (Collector* c : on) c->prepare(envv, ctx);
  if (env)
    for (Collector* c : on) c->describe(*env);

  SpawnSpec spec{a.command, a.cwd, envv, ctx.probe_dir + "/stdout", ctx.probe_dir + "/stderr", b.no_new_privs};
  Target target(spec);
  ctx.root = target.pid();
  ctx.tree.assign(1, Proc{ctx.root, 0});
  for (Collector* c : on) c->start(ctx);

  ctx.t0 = mono_ns();
  rep.t0 = ctx.t0;
  try {
    target.release();
  } catch (const std::exception& e) {
    rep.status = "error";
    rep.error = e.what();
    const ExitInfo ex = target.reap();
    rep.exit_code = ex.exit_code;
    for (auto& c : all)
      for (auto m : c->metrics()) rep.out.missing(std::string(m), Status::Unknown, "target failed to start");
    rep.out.missing("time.wall", Status::Unknown, "target failed to start");
    return rep;
  }

  const int64_t deadline = timeout_s > 0 ? ctx.t0 + static_cast<int64_t>(timeout_s * 1e9) : INT64_MAX;
  int64_t next = ctx.t0 + interval_ns;
  for (;;) {
    int64_t now = mono_ns();
    if (target.wait_exit(std::min(next, deadline) - now)) break;
    now = mono_ns();
    if (g_interrupted || now >= deadline) {
      rep.status = g_interrupted ? "interrupted" : "timeout";
      target.signal_group(SIGTERM);
      if (!target.wait_exit(2'000'000'000)) {
        target.signal_group(SIGKILL);
        while (!target.wait_exit(1'000'000'000)) {}
      }
      break;
    }
    if (now >= next) {
      refresh_tree(ctx);
      for (Collector* c : on) c->sample(ctx, now - ctx.t0);
      next += interval_ns;
      if (next <= now) next = now + interval_ns;
    }
  }
  rep.wall_ns = mono_ns() - ctx.t0;

  ctx.final = true;
  refresh_tree(ctx);
  for (Collector* c : on) c->sample(ctx, rep.wall_ns);
  for (int i = 0; i < 3; ++i) ctx.self_io[i] = read_file("/proc/self/io").value_or("");
  const ExitInfo ex = target.reap();
  ctx.self_io[3] = read_file("/proc/self/io").value_or("");
  rep.exit_code = ex.exit_code;
  rep.term_signal = ex.term_signal;
  if (rep.status == "ok" && (ex.term_signal || ex.exit_code.value_or(0) != 0)) rep.status = "failed";
  ctx.ru = ex.ru;
  ctx.wall_ns = rep.wall_ns;

  rep.out.put("time.wall", static_cast<double>(rep.wall_ns) / 1e9);
  for (Collector* c : on) {
    try {
      c->finish(ctx, rep.out);
    } catch (const std::exception& e) {
      for (auto m : c->metrics()) rep.out.missing(std::string(m), Status::Error, e.what());
    }
  }

  // Explicit unknowns: every registered metric ends with a value or a reason.
  std::set<std::string> emitted;
  for (const auto& m : rep.out.metrics) emitted.insert(m.metric);
  for (auto& c : all) {
    const bool enabled = std::find(on.begin(), on.end(), c.get()) != on.end();
    for (auto m : c->metrics()) {
      if (emitted.count(std::string(m))) continue;
      if (!enabled)
        rep.out.missing(std::string(m), Status::NotCollected,
                        c->deep() ? "deep collector off (--deep=" + std::string(c->name()) + ")"
                                  : "collector off (--only)");
      else
        rep.out.missing(std::string(m), Status::Unknown, "collector '" + std::string(c->name()) + "' emitted no value");
    }
  }

  rep.stdout_tail = tail_of(ctx.probe_dir + "/stdout", b.max_tail_bytes);
  rep.stderr_tail = tail_of(ctx.probe_dir + "/stderr", b.max_tail_bytes);
  return rep;
}
#else
constexpr std::string_view native_os =
#ifdef _WIN32
    "Windows";
#else
    "macOS";
#endif

json collector_settings(const CollectArgs& a) {
  json settings = json::object();
  for (const std::string_view name : {"cpu", "memory", "gpu", "io", "network", "energy", "os",
                                    "instruction", "profile", "alloc", "cuda"})
    settings[std::string(name)] = is_on(name, name == "alloc" || name == "cuda", a);
  return settings;
}

std::string_view metric_collector(std::string_view id) {
  if (id.starts_with("time.cpu")) return "cpu";
  if (id.starts_with("memory.alloc.")) return "alloc";
  if (id.starts_with("instruction.profile.")) return "profile";
  return id.substr(0, id.find('.'));
}

fs::path make_native_temp_dir() {
  const auto temp = fs::temp_directory_path();
  std::random_device random;
  for (int attempt = 0; attempt < 32; ++attempt) {
    const auto path = temp / ("wz-" + std::to_string(random()) + "-" + std::to_string(random()));
    if (fs::create_directory(path)) return path;
  }
  throw std::runtime_error("cannot create temporary output directory");
}

Rep run_once(const CollectArgs& a, const Budget& b, double timeout_s, int64_t, json* env) {
  Rep rep;
  if (env) {
    (*env)["os"] = native_os;
    (*env)["cpu_time_scope"] =
#ifdef _WIN32
        "target process";
#else
        "target and descendants reaped by it";
#endif
    (*env)["peak_rss_scope"] = "single process";
  }
  struct Cleanup {
    fs::path dir;
    ~Cleanup() {
      std::error_code ec;
      fs::remove_all(dir, ec);
    }
  } temp{make_native_temp_dir()};
  const auto stdout_path = temp.dir / "stdout";
  const auto stderr_path = temp.dir / "stderr";
  const NativeExit result = run_native(a, timeout_s, stdout_path, stderr_path);
  rep.status = result.status;
  rep.exit_code = result.exit_code;
  rep.term_signal = result.signal;
  rep.t0 = result.started_ns;
  rep.wall_ns = result.wall_ns;
  rep.error = result.error;
  rep.stdout_tail = tail_of(stdout_path, b.max_tail_bytes);
  rep.stderr_tail = tail_of(stderr_path, b.max_tail_bytes);
  const auto settings = collector_settings(a);
  const auto wall = static_cast<double>(rep.wall_ns) / 1e9;
  const auto cpu = result.user_s && result.system_s
                       ? std::optional<double>(*result.user_s + *result.system_s)
                       : std::nullopt;
  const std::map<std::string_view, std::optional<double>> observations{
      {"time.wall", wall}, {"time.cpu", cpu}, {"time.cpu.user", result.user_s},
      {"time.cpu.system", result.system_s}, {"memory.rss.peak", result.peak_rss_bytes},
      {"cpu.cores.mean", cpu && wall > 0 ? std::optional<double>(*cpu / wall) : std::nullopt}};
  for (const auto& definition : kMetrics) {
    const std::string id(definition.id);
    const auto collector = metric_collector(id);
    const auto observed = observations.find(id);
    if (rep.status == "error")
      rep.out.missing(id, Status::Unknown, "target failed to start or complete measurement");
    else if (id != "time.wall" && !settings.value(std::string(collector), true))
      rep.out.missing(id, Status::NotCollected, collector == "alloc" || collector == "cuda"
                          ? "deep collector off (--deep=" + std::string(collector) + ")" : "collector off (--only)");
    else if (observed == observations.end())
      rep.out.missing(id, Status::Unsupported, "collector unavailable on " + std::string(native_os));
    else if (!observed->second)
      rep.out.missing(id, Status::Unknown, "native process accounting did not return a value");
    else
      rep.out.put(id, *observed->second);
  }
  return rep;
}
#endif

// ---- merge repetitions: mean and sample stddev per (node, metric) ----
Output merge(std::vector<Rep>& reps) {
  if (reps.size() == 1) return std::move(reps.front().out);
  Output out;
  std::map<std::pair<NodeRef, std::string>, std::vector<const MetricValue*>> by_key;
  for (const Rep& r : reps)
    for (const auto& m : r.out.metrics) by_key[{m.node, m.metric}].push_back(&m);
  const auto n_reps = static_cast<int64_t>(reps.size());
  for (auto& [key, vals] : by_key) {
    std::vector<double> ok;
    const MetricValue* bad = nullptr;
    for (auto* v : vals) {
      if (v->status == Status::Ok) ok.push_back(*v->value);
      else if (!bad) bad = v;
    }
    if (ok.empty()) {
      out.metrics.push_back(*bad);
      continue;
    }
    double mean = 0;
    for (double x : ok) mean += x;
    mean /= static_cast<double>(ok.size());
    MetricValue m = *vals.front();
    m.status = Status::Ok;
    m.value = mean;
    m.samples = static_cast<int64_t>(ok.size());
    m.error.reset();
    if (ok.size() >= 2) {
      double ss = 0;
      for (double x : ok) ss += (x - mean) * (x - mean);
      m.error = std::sqrt(ss / static_cast<double>(ok.size() - 1));
    }
    m.reason = static_cast<int64_t>(ok.size()) < n_reps
                   ? std::to_string(ok.size()) + "/" + std::to_string(n_reps) + " repetitions observed" +
                         (bad ? "; " + std::string(to_string(bad->status)) + ": " + bad->reason : "")
                   : "";
    out.metrics.push_back(std::move(m));
  }
  std::map<NodeRef, Node> nodes;
  std::map<std::tuple<NodeRef, std::string, NodeRef>, Relation> rels;
  for (Rep& r : reps) {
    for (auto& nd : r.out.nodes) nodes[nd.ref] = nd;
    for (auto& rl : r.out.relations) rels[{rl.src, rl.kind, rl.dst}] = rl;
  }
  for (auto& [k, nd] : nodes) out.nodes.push_back(std::move(nd));
  for (auto& [k, rl] : rels) out.relations.push_back(std::move(rl));
  out.events = std::move(reps.back().out.events);
  return out;
}

std::size_t cap_events(std::vector<Event>& ev, std::size_t max) {
  if (ev.size() <= max) return 0;
  const std::size_t stride = (ev.size() + max - 1) / max;
  std::map<std::pair<NodeRef, std::string>, std::size_t> seen;
  std::vector<Event> kept;
  for (auto& e : ev)
    if (seen[{e.node, e.name}]++ % stride == 0) kept.push_back(std::move(e));
  const std::size_t dropped = ev.size() - kept.size();
  ev = std::move(kept);
  return dropped;
}

// ---- persistence ----
void persist(Db& db, int64_t run, Output& out) {
  std::map<NodeRef, int64_t> ids;
  Stmt node = db.prepare(
      "INSERT INTO nodes(run_id,kind,key,name,attrs) VALUES(?1,?2,?3,?4,?5) "
      "ON CONFLICT(run_id,kind,key) DO UPDATE SET name=excluded.name, attrs=excluded.attrs RETURNING id");
  auto node_id = [&](const NodeRef& r, const std::string& name, const std::string& attrs, bool update) {
    if (auto it = ids.find(r); it != ids.end() && !update) return it->second;
    node.bind(1, run).bind(2, r.kind).bind(3, r.key).bind(4, name.empty() ? r.key : name).bind(5, attrs);
    node.step();
    const int64_t id = node.i64(0);
    node.reset();
    ids[r] = id;
    return id;
  };
  node_id(run_node(), "run " + std::to_string(run), "{}", true);
  for (auto& n : out.nodes) node_id(n.ref, n.name, n.attrs.empty() ? "{}" : n.attrs, true);
  auto ref_id = [&](const NodeRef& r) { return node_id(r, r.key, "{}", false); };

  std::map<std::pair<NodeRef, std::string>, MetricValue*> dedup;
  for (auto& m : out.metrics) dedup[{m.node, m.metric}] = &m;
  Stmt met = db.prepare(
      "INSERT INTO metrics(run_id,node_id,metric_id,def_version,value,status,reason,samples,error,t_ns) "
      "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10)");
  for (auto& [k, m] : dedup) {
    const MetricDef* def = find_metric(m->metric);
    if (!def) throw std::logic_error("unregistered metric: " + m->metric);
    std::optional<double> v = m->status == Status::Ok ? m->value : std::nullopt;
    if (v && !std::isfinite(*v)) {
      v.reset();
      m->status = Status::Error;
      m->reason = "non-finite value";
    }
    met.bind(1, run).bind(2, ref_id(m->node)).bind(3, m->metric).bind(4, static_cast<int64_t>(def->version));
    met.bind(5, v).bind(6, to_string(v ? Status::Ok : (m->status == Status::Ok ? Status::Error : m->status)));
    met.bind(7, m->reason).bind(8, m->samples).bind(9, m->error).bind(10, m->t_ns);
    met.run();
  }
  Stmt ev = db.prepare(
      "INSERT INTO events(run_id,node_id,kind,name,t_ns,dur_ns,value,attrs) VALUES(?1,?2,?3,?4,?5,?6,?7,?8)");
  for (const auto& e : out.events) {
    ev.bind(1, run).bind(2, ref_id(e.node)).bind(3, e.kind).bind(4, e.name).bind(5, e.t_ns).bind(6, e.dur_ns);
    ev.bind(7, e.value);
    if (e.attrs.empty()) ev.bind(8, std::nullopt);
    else ev.bind(8, e.attrs);
    ev.run();
  }
  Stmt rel = db.prepare(
      "INSERT OR IGNORE INTO relations(run_id,src,dst,kind,evidence) VALUES(?1,?2,?3,?4,?5)");
  for (const auto& r : out.relations) {
    rel.bind(1, run).bind(2, ref_id(r.src)).bind(3, ref_id(r.dst)).bind(4, r.kind).bind(5, r.evidence);
    rel.run();
  }
}

}  // namespace

json collect(Db& db, const CollectArgs& in, const Budget& b) {
  if (in.command.empty()) throw std::runtime_error("collect: missing command");
  CollectArgs a = in;
  std::vector<std::string> notes;
  const auto collectors = collector_settings(a);
  {
    for (const auto* list : {&a.deep, &a.only})
      for (const auto& n : *list)
        if (n != "all" && !collectors.contains(n)) throw std::runtime_error("unknown collector '" + n + "'");
  }
  const double timeout = a.timeout_s > 0 ? clamp_noted(a.timeout_s, 0.001, b.max_seconds, "timeout_s", notes)
                                         : b.max_seconds;
  const int repeat = static_cast<int>(clamp_noted(a.repeat, 1, b.max_repeat, "repeat", notes));
  const int interval_ms = static_cast<int>(clamp_noted(a.interval_ms, b.min_interval_ms, 60'000, "interval_ms", notes));
  std::error_code ec;
  const auto cwd = fs::absolute(a.cwd.empty() ? fs::current_path()
                                             : fs::path(std::u8string(a.cwd.begin(), a.cwd.end())), ec);
  if (ec || !fs::is_directory(cwd, ec)) throw std::runtime_error("collect: cwd is not a directory: " + a.cwd);
  const auto cwd_utf8 = cwd.u8string();
  a.cwd.assign(cwd_utf8.begin(), cwd_utf8.end());

  const ClockCalibration cal = calibrate_clock();
  json env = json::object();
  env["wz_version"] = WZ_VERSION;

  Stmt ins = db.prepare(
      "INSERT INTO runs(label,command,cwd,status,started_at_ns,mono_start_ns,clock_offset_ns,clock_error_ns,"
      "wz_version) VALUES(?1,?2,?3,'running',?4,?5,?6,?7,?8)");
  if (a.label.empty()) ins.bind(1, std::nullopt);
  else ins.bind(1, a.label);
  ins.bind(2, json(a.command).dump()).bind(3, a.cwd).bind(4, cal.real_ns).bind(5, cal.mono_ns);
  ins.bind(6, cal.offset_ns).bind(7, cal.error_ns).bind(8, WZ_VERSION);
  ins.run();
  const int64_t run = db.last_id();

  std::vector<Rep> reps;
  json rep_info = json::array();
  for (int i = 0; i < repeat && (i == 0 || !g_interrupted); ++i) {
    reps.push_back(run_once(a, b, timeout, int64_t{interval_ms} * 1'000'000, i == 0 ? &env : nullptr));
    const Rep& r = reps.back();
    rep_info.push_back({{"status", r.status}, {"exit_code", opt_json(r.exit_code)},
                        {"term_signal", opt_json(r.term_signal)},
                        {"wall_s", static_cast<double>(r.wall_ns) / 1e9}});
    if (r.status == "error" || r.status == "interrupted") break;
  }
  const Rep& last = reps.back();
  std::string status = "ok";
  for (const Rep& r : reps)
    if (r.status != "ok") {
      status = r.status;
      break;
    }
  const std::string error = last.error;
  const auto exit_code = last.exit_code;
  const auto term_signal = last.term_signal;
  const int64_t t0_last = last.t0, t0_first = reps.front().t0, wall_last = last.wall_ns;
  const std::string out_tail = last.stdout_tail, err_tail = last.stderr_tail;

  Output out = merge(reps);
  const std::size_t dropped = cap_events(out.events, b.max_events);

  json cond = {{"interval_ms", interval_ms}, {"timeout_s", timeout},     {"repeat", repeat},
               {"collectors", collectors},   {"user_space_only", true},  {"repetitions", rep_info},
               {"events_from_repetition", reps.size()}, {"events_dropped", dropped},
               {"no_new_privs", b.no_new_privs},         {"notes", notes}};
#ifndef __linux__
  cond["no_new_privs"] = false;
#endif
  if (!error.empty()) cond["error"] = error;

  {
    Db::Tx tx(db);
    persist(db, run, out);
    Stmt up = db.prepare(
        "UPDATE runs SET status=?2, exit_code=?3, term_signal=?4, ended_at_ns=?5, started_at_ns=?6, "
        "mono_start_ns=?7, env=?8, conditions=?9, stdout_tail=?10, stderr_tail=?11 WHERE id=?1");
    up.bind(1, run).bind(2, status).bind(3, exit_code).bind(4, term_signal);
    up.bind(5, cal.offset_ns + t0_last + wall_last).bind(6, cal.offset_ns + t0_first).bind(7, t0_last);
    up.bind(8, env.dump(-1, ' ', false, json::error_handler_t::replace));
    up.bind(9, cond.dump(-1, ' ', false, json::error_handler_t::replace));
    up.bind(10, out_tail).bind(11, err_tail);
    up.run();
    tx.commit();
  }

  json j = {{"view", "collect"}, {"run", run}, {"status", status}, {"exit_code", opt_json(exit_code)},
            {"term_signal", opt_json(term_signal)}, {"repeat", reps.size()}, {"notes", notes}};
  if (!error.empty()) j["error"] = error;
  QueryArgs q;
  q.run = std::to_string(run);
  j["summary"] = query(db, q, b);
  return j;
}

std::string render_collect(const json& j) {
  std::string s;
  for (const auto& n : j["notes"]) s += "note: " + n.get<std::string>() + "\n";
  if (j.contains("error")) s += "error: " + j["error"].get<std::string>() + "\n";
  return s + render_query(j["summary"]);
}

}  // namespace wz
