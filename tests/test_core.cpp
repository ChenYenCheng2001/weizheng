// Unit and in-process integration tests for the core. Plain CHECKs, one binary, CTest runs it.

#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "collectors/collector.hpp"
#include "json_compare.hpp"
#include "metrics.hpp"
#include "ops.hpp"
#include "stats.hpp"
#include "schema_sql.hpp"
#ifdef __linux__
#include "target.hpp"
#endif

using namespace wz;
namespace fs = std::filesystem;

namespace wz {
json mcp_tool_list();
json mcp_call_tool(std::unique_ptr<Db>& db, const std::string& db_path, const json& params);
}  // namespace wz

static int g_failed = 0;
#define CHECK(cond)                                                                 \
  do {                                                                              \
    if (!(cond)) {                                                                  \
      std::fprintf(stderr, "  %s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
      ++g_failed;                                                                   \
    }                                                                               \
  } while (0)

static std::string temp_db() {
  static int n = 0;
  const fs::path dir = fs::temp_directory_path() / ("wz-test-" + std::to_string(getpid()));
  fs::create_directories(dir);
  return (dir / ("t" + std::to_string(++n) + ".db")).string();
}

static int64_t scalar(const Db& db, const std::string& sql) {
  Stmt s = db.prepare(sql);
  return s.step() ? s.i64(0) : -1;
}

// ---- tests ----
static void registry_ownership() {
  std::map<std::string, int> owners;
  for (auto& c : make_collectors())
    for (auto m : c->metrics()) {
      ++owners[std::string(m)];
      CHECK(find_metric(m) != nullptr);
    }
  owners["time.wall"]++;  // measured by collect itself
  for (const auto& m : kMetrics) {
    if (owners[std::string(m.id)] != 1) std::fprintf(stderr, "  owner count %d for %s\n", owners[std::string(m.id)], std::string(m.id).c_str());
    CHECK(owners[std::string(m.id)] == 1);
  }
}

static void db_migration_and_defs() {
  const std::string p = temp_db();
  {
    Db db(p);
    CHECK(db.schema_version() == static_cast<int>(std::size(kMigrations)));
    CHECK(scalar(db, "SELECT count(*) FROM metric_defs") == static_cast<int64_t>(kMetricCount));
  }
  { Db again(p); CHECK(again.schema_version() == static_cast<int>(std::size(kMigrations))); }  // idempotent
  {
    Db db(p);
    db.exec("UPDATE metric_defs SET unit='x' WHERE id='time.wall'");
  }
  bool threw = false;
  try {
    Db tampered(p);
  } catch (const std::exception&) {
    threw = true;
  }
  CHECK(threw);  // a definition change without a version bump is refused
}

static int64_t synthetic_run(Db& db, const char* label, std::vector<std::tuple<const char*, double, const char*>> m) {
  db.exec(std::string("INSERT INTO runs(label,command,cwd,status,started_at_ns,mono_start_ns,clock_offset_ns,clock_error_ns,wz_version) "
                      "VALUES('") + label + "','[\"x\"]','/','ok',0,0,0,0,'t')");
  const int64_t run = db.last_id();
  db.exec("INSERT INTO nodes(run_id,kind,key,name) VALUES(" + std::to_string(run) + ",'run','run','run')");
  const int64_t node = db.last_id();
  for (auto& [id, v, st] : m) {
    const auto* definition = find_metric(id);
    if (!definition) throw std::invalid_argument("unknown synthetic metric: " + std::string(id));
    Stmt s = db.prepare("INSERT INTO metrics(run_id,node_id,metric_id,def_version,value,status) VALUES(?1,?2,?3,?6,?4,?5)");
    s.bind(1, run).bind(2, node).bind(3, id).bind(5, st).bind(6, static_cast<int64_t>(definition->version));
    if (std::string(st) == "ok") s.bind(4, v);
    else s.bind(4, std::nullopt);
    s.run();
  }
  return run;
}

static bool db_has_runs(const Db& db) {
  Stmt s = db.prepare("SELECT count(*) FROM runs");
  return s.step() && s.i64(0) > 0;
}

static void selectors_and_diff() {
  Db db(temp_db());
  const int64_t a = synthetic_run(db, "base", {{"time.wall", 2.0, "ok"}, {"memory.rss.peak", 100e6, "ok"},
                                               {"gpu.util.sampled_mean", 50, "ok"}, {"io.read.bytes", 1000, "ok"}});
  const int64_t b = synthetic_run(db, "cand", {{"time.wall", 1.0, "ok"}, {"memory.rss.peak", 200e6, "ok"},
                                               {"gpu.util.sampled_mean", 0, "unsupported"}, {"io.read.bytes", 1010, "ok"}});
  CHECK(resolve_run(db, "last") == b);
  CHECK(resolve_run(db, "last~1") == a);
  CHECK(resolve_run(db, "base") == a);
  CHECK(resolve_run(db, std::to_string(a)) == a);
  bool threw = false;
  try {
    resolve_run(db, "nope");
  } catch (const std::exception&) {
    threw = true;
  }
  CHECK(threw);

  DiffArgs d;
  d.a = "base";
  d.b = "cand";
  const json j = diff(db, d, Budget::cli());
  CHECK(j["verdict"] == "trade-off");
  CHECK(j["better"] == 1 && j["worse"] == 1);
  CHECK(j["unchanged"] == 1);  // io.read.bytes +1% is below threshold (and the 64 KiB floor)
  CHECK(j["unknown"].size() == 1 && j["unknown"][0]["metric"] == "gpu.util.sampled_mean");
  const std::string text = render_diff(j);
  CHECK(text.find("verdict: trade-off") != std::string::npos);

  // Regression: only a worse direction; improvement: only better; noise below threshold: none.
  synthetic_run(db, "slow", {{"time.wall", 2.6, "ok"}, {"memory.rss.peak", 100e6, "ok"}});
  synthetic_run(db, "fast", {{"time.wall", 1.5, "ok"}, {"memory.rss.peak", 101e6, "ok"}});
  d.b = "slow";
  CHECK(diff(db, d, Budget::cli())["verdict"] == "regression");
  d.b = "fast";
  CHECK(diff(db, d, Budget::cli())["verdict"] == "improvement");
  d.a = "fast";
  d.b = "fast";
  CHECK(diff(db, d, Budget::cli())["verdict"] == "no significant change");
}

// Device-wide GPU readings and observation quality must not describe a program that never used the GPU.
static void attribution_and_headline() {
  Db db(temp_db());
  const double mib = 1024 * 1024;
  auto cpu_run = [&](const char* label, double wall, double energy, double unresolved, double delta) {
    return synthetic_run(db, label, {{"time.wall", wall, "ok"}, {"memory.rss.peak", 100e6, "ok"},
                                     {"gpu.memory.total", 8192 * mib, "ok"},
                                     {"gpu.memory.used.sampled_max", 1400 * mib, "ok"},
                                     {"gpu.memory.used.delta_max", delta, "ok"}, {"energy.gpu", energy, "ok"},
                                     {"instruction.profile.unresolved_ratio", unresolved, "ok"}});
  };
  auto summary_of = [&](const char* label) {
    QueryArgs q;
    q.run = label;
    return query(db, q, Budget::cli());
  };
  auto gpu_group = [](const json& j) {
    for (const auto& g : j["groups"])
      if (g["group"] == "gpu") return g;
    return json();
  };
  cpu_run("cpu_base", 2.0, 96.8, 0.0001, 0);
  cpu_run("cpu_cand", 1.0, 4.8, 0.004, 60.8 * mib);  // another process moved the device
  const json s = summary_of("cpu_base");
  CHECK(!gpu_group(s).contains("share") && gpu_group(s)["attribution"] == "device-wide");
  CHECK(!s.contains("expanded") || s["expanded"]["group"] != "gpu");
  CHECK(render_query(s).find("gpu (device-wide, no target use seen)") != std::string::npos);

  DiffArgs d;
  d.a = "cpu_base";
  d.b = "cpu_cand";
  json j = diff(db, d, Budget::cli());
  CHECK(j["verdict"] == "improvement");                 // only time.wall counts
  CHECK(j["better"] == 1 && j["worse"] == 0);
  CHECK(j["headline"].size() == 2);                     // time.cpu was not recorded: never invented
  CHECK(j["headline"][0]["metric"] == "time.wall" && j["headline"][0]["class"] == "better");
  CHECK(j["headline"][1]["metric"] == "memory.rss.peak" && j["headline"][1]["class"] == "unchanged");
  CHECK(render_change(j["headline"][1]).rfind("same    memory.rss.peak", 0) == 0);

  // WDDM counters replace the guess: 0 means no GPU use, however much the device moved.
  synthetic_run(db, "wddm_none", {{"time.wall", 1.0, "ok"}, {"gpu.memory.total", 8192 * mib, "ok"},
                                  {"gpu.memory.used.sampled_max", 1400 * mib, "ok"},
                                  {"gpu.memory.used.delta_max", 900 * mib, "ok"},
                                  {"gpu.process.memory.dedicated.sampled_max", 0, "ok"}});
  CHECK(gpu_group(summary_of("wddm_none"))["attribution"] == "device-wide");
  synthetic_run(db, "wddm_used", {{"time.wall", 1.0, "ok"}, {"gpu.memory.total", 8192 * mib, "ok"},
                                  {"gpu.memory.used.sampled_max", 1400 * mib, "ok"},
                                  {"gpu.process.memory.dedicated.sampled_max", 20 * mib, "ok"}});
  CHECK(gpu_group(summary_of("wddm_used")).contains("share"));

  // Ratios never decide: a faster program with a worse branch miss ratio and IPC is an improvement.
  synthetic_run(db, "ratio_base", {{"time.wall", 2.0, "ok"}, {"instruction.ipc", 1.2, "ok"},
                                   {"instruction.branch.miss_ratio", 0.001, "ok"}});
  synthetic_run(db, "ratio_cand", {{"time.wall", 1.0, "ok"}, {"instruction.ipc", 0.5, "ok"},
                                   {"instruction.branch.miss_ratio", 0.004, "ok"}});
  d.a = "ratio_base";
  d.b = "ratio_cand";
  CHECK(diff(db, d, Budget::cli())["verdict"] == "improvement");

  // A target that does use the GPU keeps its share, expansion and GPU regressions.
  cpu_run("gpu_base", 1.0, 5, 0, 655 * mib);
  cpu_run("gpu_cand", 1.0, 50, 0, 655 * mib);
  const json g = summary_of("gpu_base");
  CHECK(gpu_group(g).contains("share") && !gpu_group(g).contains("attribution"));
  CHECK(render_query(g).find("expanded (largest share: ") != std::string::npos);
  CHECK(g["expanded"]["group"] == "gpu");
  d.a = "gpu_base";
  d.b = "gpu_cand";
  j = diff(db, d, Budget::cli());  // energy.gpu is worse: listed, but only time, CPU and memory decide
  CHECK(j["verdict"] == "no significant change" && j["listed"] == 1);
  CHECK(render_diff(j).find("worse*") != std::string::npos);
}

// What the GPU pilot lacked: kernels and copies on the `wz run` lines, the way to them, and other programs on the GPU.
static void gpu_work_and_others() {
  Db db(temp_db());
  const double mib = 1024 * 1024;
  auto put = [&](int64_t run, const char* kind, const char* key, const char* name, const char* metric, double v,
                 const char* status = "ok", const char* reason = "") {
    db.exec(std::string("INSERT OR IGNORE INTO nodes(run_id,kind,key,name) VALUES(") + std::to_string(run) + ",'" + kind +
            "','" + key + "','" + name + "')");
    Stmt n = db.prepare("SELECT id FROM nodes WHERE run_id=?1 AND kind=?2 AND key=?3");
    n.bind(1, run).bind(2, kind).bind(3, key);
    n.step();
    if (!metric) return;
    Stmt s = db.prepare("INSERT INTO metrics(run_id,node_id,metric_id,def_version,value,status,reason) VALUES(?1,?2,?3,1,?4,?5,?6)");
    s.bind(1, run).bind(2, n.i64(0)).bind(3, metric).bind(5, status).bind(6, reason);
    if (std::string(status) == "ok") s.bind(4, v);
    else s.bind(4, std::nullopt);
    s.run();
  };
  auto summary_of = [&](int64_t run) {
    QueryArgs q;
    q.run = std::to_string(run);
    return query(db, q, Budget::cli());
  };
  const int64_t plain = synthetic_run(db, "plain", {{"time.wall", 3.15, "ok"}, {"gpu.memory.total", 8192 * mib, "ok"},
                                                    {"gpu.memory.used.sampled_max", 1400 * mib, "ok"},
                                                    {"gpu.memory.used.delta_max", 655 * mib, "ok"},
                                                    {"gpu.others.sampled_max", 0, "ok"}});
  put(plain, "run", "run", "run", "cuda.kernel.time", 0, "not_collected", "deep collector off (--deep=cuda)");
  const std::string brief = render_collect_brief({{"notes", json::array()}, {"run", plain}, {"summary", summary_of(plain)}});
  CHECK(brief.find("-> --deep=cuda") != std::string::npos);
  CHECK(brief.find("other programs") == std::string::npos);

  // A wz built without CUPTI (the Linux release): no pointer to a flag that cannot work, but why and where else.
  const int64_t noprobe = synthetic_run(db, "noprobe", {{"time.wall", 3.15, "ok"}, {"gpu.memory.total", 8192 * mib, "ok"},
                                                        {"gpu.memory.used.sampled_max", 1400 * mib, "ok"},
                                                        {"gpu.memory.used.delta_max", 655 * mib, "ok"}});
  put(noprobe, "run", "run", "run", "cuda.kernel.time", 0, "unsupported",
      "probe not built (needs the CUDA toolkit with CUPTI when building wz) [via: nsys]");
  const std::string bare = render_collect_brief({{"notes", json::array()}, {"run", noprobe}, {"summary", summary_of(noprobe)}});
  CHECK(bare.find("? cuda.* unsupported: probe not built (needs the CUDA toolkit with CUPTI when building wz) -> nsys\n") !=
        std::string::npos);
  CHECK(bare.find("--deep=cuda") == std::string::npos);

  const int64_t deep = synthetic_run(db, "deep", {{"time.wall", 3.15, "ok"}, {"gpu.memory.total", 8192 * mib, "ok"},
                                                  {"gpu.memory.used.sampled_max", 1400 * mib, "ok"},
                                                  {"gpu.memory.used.delta_max", 655 * mib, "ok"},
                                                  {"gpu.others.sampled_max", 1, "ok"}});
  put(deep, "kernel", "k1", "step(Grid, float const*, (anonymous namespace)::T*)", "cuda.kernel.time", 2.48);
  put(deep, "kernel", "k1", "", "cuda.kernel.count", 120);
  put(deep, "memcpy", "DtoH", "DtoH", "cuda.memcpy.time", 0.0315);
  put(deep, "memcpy", "DtoH", "", "cuda.memcpy.count", 121);
  put(deep, "other_process", "pid:298", "gputest (pid 298)", nullptr, 0);
  const std::string text = render_collect_brief({{"notes", json::array()}, {"run", deep}, {"summary", summary_of(deep)}});
  CHECK(text.find("kernels      79% step x120 · 1% copy DtoH x121\n") != std::string::npos);
  CHECK(text.find("--deep=cuda") == std::string::npos);  // it is on
  CHECK(text.find("! other programs used the GPU during this run (gputest (pid 298))") != std::string::npos);

  DiffArgs d;
  d.a = "deep";
  d.b = "plain";
  const json j = diff(db, d, Budget::cli());
  bool named = false;
  for (const auto& c : j["context"])
    named = named || c.get<std::string>().find("in run " + std::to_string(deep) + " only (gputest (pid 298))") != std::string::npos;
  CHECK(named);
  d.a = "plain";
  CHECK(diff(db, d, Budget::cli())["context"].empty());
}

static void statistics() {
  const std::vector<double> a{1, 2, 3, 4, 5}, b{6, 7, 8, 9, 10};
  auto near = [](double x, double y) { return std::fabs(x - y) < 1e-6; };
  CHECK(near(mann_whitney(a, b), 2.0 / 252));           // complete separation, exact
  CHECK(near(mann_whitney({1, 2, 3}, {4, 5, 6}), 0.1));  // three against three can never reach 0.05
  CHECK(near(mann_whitney({1, 4, 6}, {2, 3, 5}), 1.0));
  CHECK(near(mann_whitney({1, 2, 3, 7}, {4, 5, 6, 8}), 14.0 / 70));  // U = 3, as in printed tables
  CHECK(mann_whitney({5, 5, 5, 5}, {5, 5, 5, 5}) == 1);  // nothing but ties
  CHECK(near(smallest_p(5, 5), 2.0 / 252) && near(smallest_p(5, 10), 2.0 / 3003));
  CHECK(median({3, 1, 2}) == 2 && median({4, 1, 2, 3}) == 2.5);
  CHECK(!compare({1, 2, 3}, {10, 11, 12}, 0.05).possible);
  std::vector<double> ten, far, near10;
  for (int i = 0; i < 10; ++i) {
    ten.push_back(100 + i);
    far.push_back(160 + i);
    near10.push_back(108 + i);  // apart, but by 8%
  }
  CHECK(near(mann_whitney(ten, far), 2 / 184756.0));
  CHECK(compare(ten, far, 0.05).clear && compare(far, ten, 0.05).clear);
  CHECK(!compare(ten, near10, 0.05).clear && mann_whitney(ten, near10) < 0.002);
  CHECK(!compare(ten, far, 0.80).clear);                        // a stricter threshold than 1.1 counts
  CHECK(compare(a, {60, 61, 62, 63, 64}, 0.05).p > 0.002);      // five against five cannot reach it
  CHECK(!compare(a, {60, 61, 62, 63, 64}, 0.05).possible && smallest_p(7, 7) < kAlpha && smallest_p(6, 6) >= kAlpha);
  CHECK(mann_whitney({1, 1, 1, 2}, {1, 1, 2, 2}) > 0.5);        // ties never make it more significant
  CHECK(enough(4, 3) && !enough(3, 4) && !enough(9, 2.9) && enough(10, 0.1) && enough(1, 31) && !enough(3, 29));
  CHECK(enough(4, 3, 10) && !enough(4, 3, 4) && !enough(9, 9, 4) && enough(10, 9, 4));  // until the comparison can be decided
  CHECK(smallest_p(4, 10) < kAlpha && smallest_p(4, 9) >= kAlpha && enough(6, 3, 7) && !enough(5, 3, 7));
}

static void repeat_auto() {
  Db db(temp_db());
  CollectArgs c;
  c.command = {"true"};
  c.only = {"cpu", "memory"};
  c.repeat = 0;
  const json first = collect(db, c, Budget::cli());
  CHECK(first["repeat"] == 10);
  CHECK(load_samples(db, first["run"]).at("time.wall").size() == first["repeat"].get<std::size_t>());
  c.compare = "same";
  const json again = collect(db, c, Budget::cli());
  const int n = again["repeat"];
  CHECK(n >= 5 && n <= 10);
  CHECK(again["diff"]["headline"][0]["n"][1] == n && again["diff"]["headline"][0].contains("p"));
  c.repeat = 1;
  const json single = collect(db, c, Budget::cli());
  CHECK(single["diff"]["verdict"] != "improvement" && single["diff"]["verdict"] != "regression");  // 1 against many: no verdict
  CollectArgs x;
  x.command = {"false"};
  x.repeat = 0;
  CHECK(collect(db, x, Budget::cli())["repeat"] == 1);  // a failing program is not repeated
}

// Hot functions come from one more run that is not timed; a single run is executed once.
static void sampling_is_separate() {
  Db db(temp_db());
  const std::string log = temp_db() + ".log";
  auto runs = [&](int repeat, std::vector<std::string> only, const std::string& then) {
    std::filesystem::remove(log);
    CollectArgs c;
    c.command = {"sh", "-c", "echo x >> " + log + then};
    c.repeat = repeat;
    c.only = std::move(only);
    const json j = collect(db, c, Budget::cli());
    Stmt s = db.prepare("SELECT json_extract(conditions, '$.sampling'), json_extract(conditions, '$.repeat') FROM runs WHERE id=?1");
    s.bind(1, j["run"].get<int64_t>());
    s.step();
    std::ifstream in(log);
    const auto lines = std::count(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>(), '\n');
    return std::tuple{lines, s.text(0), s.i64(1), j["summary"].dump().find("timed while sampling") != std::string::npos};
  };
  using T = std::tuple<std::ptrdiff_t, std::string, int64_t, bool>;
  CHECK(runs(3, {}, "") == (T{4, "separate", 3, false}));
  CHECK(runs(1, {}, "") == (T{1, "timed", 1, true}));
  CHECK(runs(3, {"cpu", "memory"}, "") == (T{3, "off", 3, false}));
  CHECK(runs(3, {"profile"}, "") == (T{4, "separate", 3, false}));
  CHECK(runs(0, {}, "; exit 3") == (T{1, "separate", 1, false}));  // a failing program is not run again
}

// A GPU is the card, not its position; another card is never compared. NVML's process ids are not the container's.
static void gpu_identity() {
  Db db(temp_db());
  auto run = [&](const char* label, std::vector<std::pair<const char*, const char*>> cards, double used) {
    const int64_t id = synthetic_run(db, label, {{"time.wall", 1.0, "ok"}});
    for (const auto& [key, uuid] : cards) {
      db.exec("INSERT INTO nodes(run_id,kind,key,name,attrs) VALUES(" + std::to_string(id) + ",'device','" + key + "','" + key +
              "','{\"uuid\":\"" + uuid + "\"}')");
      const int64_t node = db.last_id();
      Stmt s = db.prepare("INSERT INTO metrics(run_id,node_id,metric_id,def_version,value,status) VALUES(?1,?2,'gpu.memory.used.baseline',?3,?4,'ok')");
      s.bind(1, id).bind(2, node).bind(3, static_cast<int64_t>(find_metric("gpu.memory.used.baseline")->version)).bind(4, used += 1e9);
      s.run();
    }
  };
  run("two", {{"gpu:0", "GPU-aaa"}, {"gpu:1", "GPU-bbb"}}, 0);          // aaa 1 GB, bbb 2 GB
  run("swapped", {{"gpu:0", "GPU-bbb"}, {"gpu:1", "GPU-aaa"}}, 4e9);    // bbb 5 GB, aaa 6 GB
  run("other", {{"gpu:0", "GPU-ccc"}}, 0);
  DiffArgs d;
  d.a = "two";
  d.b = "swapped";
  d.all = true;
  std::map<std::string, std::pair<double, double>> seen;
  const json swapped = diff(db, d, Budget::cli());
  for (const auto& c : swapped["changes"])
    if (c["metric"] == "gpu.memory.used.baseline") seen[c["node"]] = {c["a"], c["b"]};
  CHECK(seen.size() == 2 && seen["gpu:0"] == std::pair(1e9, 6e9) && seen["gpu:1"] == std::pair(2e9, 5e9));
  d.b = "other";
  const json other = diff(db, d, Budget::cli());
  for (const auto& c : other["changes"]) CHECK(c["metric"] != "gpu.memory.used.baseline");  // ccc is neither of them
  CHECK(initial_pid_namespace("pid:[4026531836]") && !initial_pid_namespace("pid:[4026532281]") && !initial_pid_namespace(""));
}

// Result files: identical bytes, equal values, or different; never "identical" for a file the run did not write.
static void result_files() {
  auto differences = [](const char* x, const char* y, double rtol, double atol) {
    JsonComparison c;
    compare_json(json::parse(x), json::parse(y), rtol, atol, c);
    return c.different;
  };
  CHECK(differences(R"({"a":1,"b":[1.0,2]})", R"({"b":[1,2],"a":1.0})", 0, 0) == 0);           // order and 1 against 1.0
  CHECK(differences(R"({"a":1.0})", R"({"a":1.0001})", 0, 0) == 1);
  CHECK(differences(R"({"a":1.0})", R"({"a":1.0001})", 1e-3, 0) == 0);
  CHECK(differences(R"({"a":0})", R"({"a":1e-9})", 1e-3, 0) == 1 && differences(R"({"a":0})", R"({"a":1e-9})", 0, 1e-8) == 0);
  CHECK(differences("[9007199254740993]", "[9007199254740992]", 0, 0) == 1);                     // a double cannot tell these apart
  CHECK(differences(R"({"a":1,"b":2})", R"({"a":1})", 1, 1) == 1 && differences("[1,2]", "[1]", 1, 1) == 1);
  CHECK(differences(R"({"a":"x"})", R"({"a":"y"})", 1, 1) == 1 && differences(R"([true])", "[1]", 1, 1) == 1);
  CHECK(json_depth("[[[\"]]]\"]]]") == 3 && json_depth(std::string(100, '[')) > kMaxJsonDepth);

  Db db(temp_db());
  const std::string dir = temp_db() + ".d";
  fs::create_directories(dir);
  auto run = [&](const char* label, const std::string& script, double rtol) {
    CollectArgs c;
    c.label = label;
    c.command = {"sh", "-c", script};
    c.cwd = dir;
    c.only = {"cpu"};
    c.results = {"out.json"};
    c.compare = db_has_runs(db) ? "last" : "";
    c.rtol = rtol;
    return collect(db, c, Budget::cli());
  };
  run("first", "echo '{\"loss\": 0.5, \"n\": 3}' > out.json", 0);
  auto state = [](const json& j) { return j["diff"]["results"][0]["state"].get<std::string>(); };
  CHECK(state(run("same", "echo '{\"loss\": 0.5, \"n\": 3}' > out.json", 0)) == "identical");
  const json equal = run("equal", "echo '{\"n\": 3, \"loss\": 0.5000001}' > out.json", 1e-6);
  CHECK(state(equal) == "equal" && render_diff(equal["diff"]).find("result out.json: equal") != std::string::npos);
  const json worse = run("worse", "echo '{\"n\": 4, \"loss\": 0.7}' > out.json", 1e-6);
  CHECK(state(worse) == "differs" && worse["diff"]["results"][0]["different"] == 2);
  CHECK(render_diff(worse["diff"]).find("/loss 0.5000001 -> 0.7") != std::string::npos);
  CHECK(state(run("text", "echo plain > out.json", 0)) == "differs");
  const json stale = run("stale", "true", 0);                                                      // the file is left over
  CHECK(state(stale) == "unknown" && stale["notes"].dump().find("was not written by this run") != std::string::npos);
}

// A name that ranks nothing is refused, with the names that do.
static void sort_names() {
  Db db(temp_db());
  const int64_t run = synthetic_run(db, "k", {{"time.wall", 1.0, "ok"}});
  for (auto [key, seconds] : {std::pair{"fast", 0.1}, {"slow", 0.9}}) {
    db.exec("INSERT INTO nodes(run_id,kind,key,name) VALUES(" + std::to_string(run) + ",'kernel','" + key + "','" + key + "')");
    Stmt s = db.prepare("INSERT INTO metrics(run_id,node_id,metric_id,def_version,value,status) VALUES(?1,?2,?3,?4,?5,'ok')");
    s.bind(1, run).bind(2, db.last_id()).bind(3, "cuda.kernel.time");
    s.bind(4, static_cast<int64_t>(find_metric("cuda.kernel.time")->version)).bind(5, std::optional<double>(seconds));
    s.run();
  }
  QueryArgs q;
  q.run = "k";
  q.node = "kernel";
  CHECK(query(db, q, Budget::cli())["nodes"][0]["key"] == "slow");
  q.sort = "cuda.kernel.time";
  CHECK(query(db, q, Budget::cli())["nodes"][0]["key"] == "slow");
  CHECK(render_query(query(db, q, Budget::cli())).find("900 ms  slow") != std::string::npos);
  for (const char* wrong : {"kernel.time", "time.wall"}) {
    q.sort = wrong;
    std::string msg;
    try {
      query(db, q, Budget::cli());
    } catch (const std::exception& e) {
      msg = e.what();
    }
    CHECK(msg.find("they have: cuda.kernel.time") != std::string::npos);
  }
}

static void formatting_and_budget() {
  CHECK(fmt_value(1536, "bytes") == "1.5 KiB");
  CHECK(fmt_value(0.0123, "s") == "12.3 ms");
  CHECK(fmt_value(12345, "count") == "12.3k");
  CHECK(fmt_value(42, "percent") == "42%");
  std::vector<std::string> notes;
  CHECK(clamp_noted(5000, 1, 600, "timeout_s", notes) == 600 && notes.size() == 1);
  std::string big;
  for (int i = 0; i < 1000; ++i) big += "line " + std::to_string(i) + "\n";
  const std::string cut = fit_output(big, 500);
  CHECK(cut.size() < 700 && cut.find("truncated") != std::string::npos);
}

static json run_collect(Db& db, std::vector<std::string> cmd, double timeout = 0, Budget b = Budget::cli()) {
  CollectArgs c;
  c.command = std::move(cmd);
  c.timeout_s = timeout;
  return collect(db, c, b);
}

static void collect_explicit_unknowns() {
  Db db(temp_db());
  const json j = run_collect(db, {"/bin/sh", "-c", "exit 3"});
  CHECK(j["status"] == "failed");
  CHECK(j["exit_code"] == 3);
  const int64_t run = j["run"];
  // Every registered metric ends with a row: a value or an explicit reason.
  CHECK(scalar(db, "SELECT count(DISTINCT metric_id) FROM metrics WHERE run_id=" + std::to_string(run)) ==
        static_cast<int64_t>(kMetricCount));
  CHECK(scalar(db, "SELECT count(*) FROM metrics WHERE run_id=" + std::to_string(run) +
                       " AND status<>'ok' AND reason=''") == 0);
  CHECK(scalar(db, "SELECT count(*) FROM metrics WHERE run_id=" + std::to_string(run) +
                       " AND metric_id='time.wall' AND status='ok' AND value>0") == 1);
}

static void collect_errors_and_timeout() {
  Db db(temp_db());
  const json e = run_collect(db, {"/nonexistent/wz-binary"});
  CHECK(e["status"] == "error");
  CHECK(e["exit_code"] == 127);
  CHECK(e.contains("error"));

  const json t = run_collect(db, {"sleep", "5"}, 0.3);
  CHECK(t["status"] == "timeout");
  const json h = run_header(db, t["run"]);
  CHECK(h["wall_s"].get<double>() < 3.0);
}

// A fork copies wz's resident memory into the child, and Linux keeps it in the child's peak RSS across exec: with
// NVML loaded, `true` peaked at 21.5 MiB. Targets come from a small spawner; 64 MiB held here must not show.
#if defined(__SANITIZE_ADDRESS__)
#define WZ_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define WZ_ASAN 1
#endif
#endif
static void rss_peak_is_the_programs() {
#if defined(__linux__) && !defined(WZ_ASAN)  // under ASan the spawner itself holds its shadow memory
  std::vector<char> held(64u << 20);
  for (std::size_t i = 0; i < held.size(); i += 4096) held[i] = 1;  // resident
  Db db(temp_db());
  const json j = run_collect(db, {"true"});
  const int64_t peak = scalar(db, "SELECT CAST(value AS INTEGER) FROM metrics WHERE run_id=" +
                                      std::to_string(j["run"].get<int64_t>()) +
                                      " AND metric_id='memory.rss.peak' AND status='ok'");
  CHECK(peak > 0 && peak < (16 << 20));
  CHECK(held[4096] == 1);
#endif
}

static void mcp_budget_and_privileges() {
  const std::string p = temp_db();
  std::unique_ptr<Db> db;
  CHECK(mcp_tool_list().size() == 3);
  // Targets started over MCP cannot gain privileges (kernel no_new_privs) and get capped budgets.
  json call = {{"name", "collect"},
               {"arguments", {{"command", {"/bin/sh", "-c", "grep NoNewPrivs /proc/self/status"}}, {"timeout_s", 99999}}}};
  json r = mcp_call_tool(db, p, call);
  CHECK(r["isError"] == false);
  const std::string text = r["content"][0]["text"];
  CHECK(text.find("timeout_s clamped") != std::string::npos);
  if (!db) return;
  QueryArgs q;
  q.run = "last";
  q.output = true;
  const json out = query(*db, q, Budget::mcp());
  CHECK(out["stdout"].get<std::string>().find("NoNewPrivs:\t1") != std::string::npos);

  json bad = {{"name", "collect"}, {"arguments", {{"command", "not-an-array"}}}};
  CHECK(mcp_call_tool(db, p, bad)["isError"] == true);
  json sql = {{"name", "query"}, {"arguments", {{"sql", "DELETE FROM runs"}}}};
  CHECK(mcp_call_tool(db, p, sql)["isError"] == true);
  json attach = {{"name", "query"}, {"arguments", {{"sql", "ATTACH '/etc/passwd' AS x"}}}};
  CHECK(mcp_call_tool(db, p, attach)["isError"] == true);
  json ok = {{"name", "query"}, {"arguments", {{"sql", "SELECT count(*) AS n FROM runs"}}}};
  CHECK(mcp_call_tool(db, p, ok)["isError"] == false);
}

static std::string stdout_sha(const Db& db, int64_t run, int64_t* bytes = nullptr) {
  Stmt s = db.prepare("SELECT stdout_sha256, stdout_bytes FROM runs WHERE id=?1");
  s.bind(1, run);
  s.step();
  if (bytes) *bytes = s.i64(1);
  return s.text(0);
}

// Full-output digests (FIPS 180-4 vectors incl. the two-block padding case) and collect+compare.
static void output_digest_and_compare() {
  Db db(temp_db());
  int64_t n = -1;
  json r = run_collect(db, {"/bin/sh", "-c", "printf abc"});
  CHECK(stdout_sha(db, r["run"], &n) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" && n == 3);
  CHECK(render_collect(r).find("stdout       3 B sha256 ba7816bf8f01: abc") != std::string::npos);  // shown in summary
  r = run_collect(db, {"true"});
  CHECK(stdout_sha(db, r["run"], &n) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" && n == 0);
  r = run_collect(db, {"/bin/sh", "-c", "printf abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"});
  CHECK(stdout_sha(db, r["run"], &n) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1" && n == 56);

  CollectArgs c;
  c.command = {"/bin/sh", "-c", "echo same"};
  c.label = "base";
  collect(db, c, Budget::cli());
  c.label = "again";
  c.compare = "base";
  json j = collect(db, c, Budget::cli());
  CHECK(j.contains("diff") && j["diff"]["output"]["stdout"]["state"] == "identical");
  CHECK(render_collect(j).find("stdout: identical") != std::string::npos);
  c.command = {"/bin/sh", "-c", "echo other"};
  c.compare = "last";  // resolved before the new run exists: the previous run
  j = collect(db, c, Budget::cli());
  CHECK(j["diff"]["output"]["stdout"]["state"] == "differs");
  CHECK(j["diff"]["a"]["label"] == "again");

  // ignore_output: the matching text does not count, everything else does, and the raw digest stays.
  CollectArgs g;
  auto printing = [&](const char* text, const char* ignore, const char* against) {
    g.command = {"/bin/sh", "-c", std::string("printf '") + text + "'"};
    g.ignore_output = ignore;
    g.compare = against;
    return collect(db, g, Budget::cli());
  };
  g.label = "timed";
  printing("sum 42 in 17 ms\n", "[0-9]+ ms", "");
  g.label.clear();
  j = printing("sum 42 in 5 ms\n", "[0-9]+ ms", "timed");
  CHECK(j["diff"]["output"]["stdout"]["state"] == "differs" && j["diff"]["output"]["stdout"]["state_ignoring"] == "identical");
  CHECK(render_collect_brief(j).find("without '[0-9]+ ms': identical") != std::string::npos);
  CHECK(printing("sum 43 in 5 ms\n", "[0-9]+ ms", "timed")["diff"]["output"]["stdout"]["state_ignoring"] == "differs");
  CHECK(printing("sum 42 in 5 ms", "[0-9]+ ms", "timed")["diff"]["output"]["stdout"]["state_ignoring"] == "differs");  // no newline
  CHECK(printing("sum 42 in 5 ms\n", "", "timed")["diff"]["output"]["stdout"]["state_ignoring"] == "unknown");
  std::string refused;
  try {
    printing("x", "[", "");
  } catch (const std::exception& e) {
    refused = e.what();
  }
  CHECK(refused.find("not a regular expression") != std::string::npos);

  // setup: runs before measuring, unobserved; a failure returns its output and records no run.
  const std::string built = (fs::temp_directory_path() / ("wz-built-" + std::to_string(getpid()))).string();
  CollectArgs s;
  s.setup = {"/bin/sh", "-c", "printf built > " + built};
  s.command = {"cat", built};
  json sj = collect(db, s, Budget::cli());
  CHECK(sj["status"] == "ok" && render_collect(sj).find(": built") != std::string::npos);
  std::filesystem::remove(built);
  const int64_t runs_before = scalar(db, "SELECT count(*) FROM runs");
  s.setup = {"/bin/sh", "-c", "echo 'mm.cpp:3: error: boom' >&2; exit 3"};
  std::string msg;
  try {
    collect(db, s, Budget::cli());
  } catch (const std::exception& e) {
    msg = e.what();
  }
  CHECK(msg.find("exited 3") != std::string::npos && msg.find("error: boom") != std::string::npos);
  CHECK(scalar(db, "SELECT count(*) FROM runs") == runs_before);
}

int main(int argc, char** argv) {
#ifdef __linux__
  // collect() forks targets from a spawner, which is this binary executed anew
  if (argc == 3 && std::string_view(argv[1]) == "__spawner") return wz::spawner_main(std::atoi(argv[2]));
#endif
  (void)argc;
  (void)argv;
  const std::pair<const char*, std::function<void()>> tests[] = {
      {"output_digest_and_compare", output_digest_and_compare},
      {"registry_ownership", registry_ownership},
      {"db_migration_and_defs", db_migration_and_defs},
      {"selectors_and_diff", selectors_and_diff},
      {"attribution_and_headline", attribution_and_headline},
      {"gpu_work_and_others", gpu_work_and_others},
      {"statistics", statistics},
      {"repeat_auto", repeat_auto},
      {"sampling_is_separate", sampling_is_separate},
      {"rss_peak_is_the_programs", rss_peak_is_the_programs},
      {"gpu_identity", gpu_identity},
      {"result_files", result_files},
      {"sort_names", sort_names},
      {"formatting_and_budget", formatting_and_budget},
      {"collect_explicit_unknowns", collect_explicit_unknowns},
      {"collect_errors_and_timeout", collect_errors_and_timeout},
      {"mcp_budget_and_privileges", mcp_budget_and_privileges},
  };
  for (const auto& [name, fn] : tests) {
    const int before = g_failed;
    try {
      fn();
    } catch (const std::exception& e) {
      std::fprintf(stderr, "  exception: %s\n", e.what());
      ++g_failed;
    }
    std::printf("%s %s\n", g_failed == before ? "PASS" : "FAIL", name);
  }
  std::error_code ec;
  fs::remove_all(fs::temp_directory_path() / ("wz-test-" + std::to_string(getpid())), ec);
  return g_failed ? 1 : 0;
}
