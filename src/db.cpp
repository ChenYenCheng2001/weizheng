#include "db.hpp"

#include <sqlite3.h>

#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "metrics.hpp"
#include "schema_sql.hpp"  // generated: kMigrations

namespace wz {

namespace fs = std::filesystem;

namespace {

fs::path utf8_path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
[[noreturn]] void fail(sqlite3* db, std::string_view what) {
  throw std::runtime_error(std::string(what) + ": " + sqlite3_errmsg(db));
}
}  // namespace

// ---- Stmt ----
Stmt::Stmt(sqlite3* db, std::string_view sql) : db_(db) {
  if (sqlite3_prepare_v2(db, sql.data(), static_cast<int>(sql.size()), &s_, nullptr) != SQLITE_OK) fail(db, "sql");
  if (!s_) throw std::runtime_error("sql: empty statement");
}
Stmt::~Stmt() { sqlite3_finalize(s_); }
Stmt::Stmt(Stmt&& o) noexcept : db_(o.db_), s_(o.s_) { o.s_ = nullptr; }

Stmt& Stmt::bind(int i, int64_t v) {
  sqlite3_bind_int64(s_, i, v);
  return *this;
}
Stmt& Stmt::bind(int i, double v) {
  sqlite3_bind_double(s_, i, v);
  return *this;
}
Stmt& Stmt::bind(int i, std::string_view v) {
  // A default string_view has data()==nullptr, which SQLite would bind as NULL.
  sqlite3_bind_text(s_, i, v.data() ? v.data() : "", static_cast<int>(v.size()), SQLITE_TRANSIENT);
  return *this;
}
Stmt& Stmt::bind(int i, std::nullopt_t) {
  sqlite3_bind_null(s_, i);
  return *this;
}

bool Stmt::step() {
  switch (sqlite3_step(s_)) {
    case SQLITE_ROW: return true;
    case SQLITE_DONE: return false;
    default: fail(db_, "step");
  }
}
void Stmt::reset() {
  sqlite3_reset(s_);
  sqlite3_clear_bindings(s_);
}
bool Stmt::null(int c) const { return sqlite3_column_type(s_, c) == SQLITE_NULL; }
int64_t Stmt::i64(int c) const { return sqlite3_column_int64(s_, c); }
double Stmt::f64(int c) const { return sqlite3_column_double(s_, c); }
std::string Stmt::text(int c) const {
  const auto* p = reinterpret_cast<const char*>(sqlite3_column_text(s_, c));
  return p ? std::string(p, static_cast<std::size_t>(sqlite3_column_bytes(s_, c))) : std::string();
}
std::optional<double> Stmt::opt_f64(int c) const { return null(c) ? std::nullopt : std::optional(f64(c)); }
std::optional<int64_t> Stmt::opt_i64(int c) const { return null(c) ? std::nullopt : std::optional(i64(c)); }
int Stmt::columns() const { return sqlite3_column_count(s_); }
int Stmt::column_type(int c) const { return sqlite3_column_type(s_, c); }
std::string Stmt::column_name(int c) const { return sqlite3_column_name(s_, c); }
bool Stmt::readonly() const { return sqlite3_stmt_readonly(s_) != 0; }

// ---- Db ----
std::string Db::default_path() {
  if (const char* p = std::getenv("WZ_DB"); p && *p) return p;
  // One database per project, whatever folder a command runs in: an existing .wz above, else the repository root.
  std::error_code ec;
  const fs::path cwd = fs::current_path(ec);
  fs::path root;
  for (fs::path d = cwd; !d.empty(); d = d.parent_path()) {
    if (root.empty() && fs::is_directory(d / ".wz", ec)) root = d;
    if (fs::exists(d / ".git", ec)) {
      if (root.empty()) root = d;
      break;
    }
    if (d == d.parent_path()) break;
  }
  if (root.empty() || root == cwd) return ".wz/wz.db";
  const auto path = (root / ".wz" / "wz.db").u8string();
  return {path.begin(), path.end()};
}

Db::Db(const std::string& path, bool readonly) : path_(path) {
  if (!readonly) {
    const auto parent = utf8_path(path).parent_path();
    if (!parent.empty() && fs::create_directories(parent) && parent.filename() == ".wz")
      std::ofstream(parent / ".gitignore") << "*\n";  // measurements never show up in the project's git status
  } else if (!fs::exists(utf8_path(path))) {
    throw std::runtime_error("no database at " + path + " (run `wz collect -- <cmd>` first)");
  }
  const int flags = readonly ? SQLITE_OPEN_READONLY : (SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE);
  if (sqlite3_open_v2(path.c_str(), &db_, flags | SQLITE_OPEN_NOMUTEX, nullptr) != SQLITE_OK) {
    std::string msg = db_ ? sqlite3_errmsg(db_) : "out of memory";
    sqlite3_close(db_);
    throw std::runtime_error("open " + path + ": " + msg);
  }
  try {
    sqlite3_busy_timeout(db_, 5000);
    exec("PRAGMA foreign_keys = ON");
    if (readonly) {
      exec("PRAGMA query_only = ON");
      if (schema_version() > static_cast<int>(std::size(kMigrations)))
        throw std::runtime_error("database schema is newer than this wz");
    } else {
      exec("PRAGMA journal_mode = WAL");
      exec("PRAGMA synchronous = NORMAL");
      migrate();
      sync_metric_defs();
    }
  } catch (...) {
    sqlite3_close(db_);
    throw;
  }
}

Db::~Db() { sqlite3_close(db_); }

void Db::exec(std::string_view sql) {
  char* err = nullptr;
  if (sqlite3_exec(db_, std::string(sql).c_str(), nullptr, nullptr, &err) != SQLITE_OK) {
    std::string msg = err ? err : sqlite3_errmsg(db_);
    sqlite3_free(err);
    throw std::runtime_error("sql: " + msg);
  }
}

int64_t Db::last_id() const { return sqlite3_last_insert_rowid(db_); }

int Db::schema_version() const {
  Stmt s(db_, "PRAGMA user_version");
  s.step();
  return static_cast<int>(s.i64(0));
}

void Db::migrate() {
  const int have = schema_version();
  const int want = static_cast<int>(std::size(kMigrations));
  if (have > want) throw std::runtime_error("database schema v" + std::to_string(have) + " is newer than this wz");
  for (int v = have; v < want; ++v) {
    Tx tx(*this);
    exec(kMigrations[v]);
    exec("PRAGMA user_version = " + std::to_string(v + 1));
    tx.commit();
  }
}

void Db::sync_metric_defs() {
  Tx tx(*this);
  Stmt ins(db_,
           "INSERT OR IGNORE INTO metric_defs(id,version,parent,unit,source,scope,type,agg,direction,fidelity,"
           "capacity_ref,limitations) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12)");
  Stmt chk(db_,
           "SELECT parent,unit,source,scope,type,agg,direction,fidelity,capacity_ref,limitations "
           "FROM metric_defs WHERE id=?1 AND version=?2");
  for (const MetricDef& m : kMetrics) {
    const std::string_view f[] = {m.parent,          m.unit,          m.source,          m.scope,
                                  to_string(m.type), to_string(m.agg), to_string(m.dir), to_string(m.fidelity),
                                  m.capacity_ref,    m.limitations};
    ins.bind(1, m.id).bind(2, static_cast<int64_t>(m.version));
    for (int i = 0; i < 10; ++i) ins.bind(i + 3, f[i]);
    ins.run();
    chk.bind(1, m.id).bind(2, static_cast<int64_t>(m.version));
    if (!chk.step()) throw std::runtime_error("metric " + std::string(m.id) + ": definition snapshot not stored");
    for (int i = 0; i < 10; ++i)
      if (chk.text(i) != f[i])
        throw std::runtime_error("metric " + std::string(m.id) + " v" + std::to_string(m.version) +
                                 " changed without a version bump");
    chk.reset();
  }
  tx.commit();
}

Db::Tx::Tx(Db& db) : db_(db) { db_.exec("BEGIN IMMEDIATE"); }
Db::Tx::~Tx() {
  if (!done_) sqlite3_exec(db_.raw(), "ROLLBACK", nullptr, nullptr, nullptr);
}
void Db::Tx::commit() {
  db_.exec("COMMIT");
  done_ = true;
}

int64_t resolve_run(const Db& db, std::string_view sel) {
  if (sel.empty()) sel = "last";
  int64_t back = 0;
  if (auto t = sel.rfind('~'); t != std::string_view::npos) {
    auto n = sel.substr(t + 1);
    if (std::from_chars(n.data(), n.data() + n.size(), back).ec != std::errc() || back < 0)
      throw std::runtime_error("bad run selector: " + std::string(sel));
    sel = sel.substr(0, t);
  }
  int64_t id = 0;
  if (!sel.empty() && std::from_chars(sel.data(), sel.data() + sel.size(), id).ptr == sel.data() + sel.size()) {
    if (back) throw std::runtime_error("use `last~N` or `<label>~N`, not `<id>~N`");
    Stmt s = db.prepare("SELECT id FROM runs WHERE id=?1");
    s.bind(1, id);
    if (s.step()) return id;
    throw std::runtime_error("no run " + std::string(sel));
  }
  Stmt s = sel == "last" ? db.prepare("SELECT id FROM runs ORDER BY id DESC LIMIT 1 OFFSET ?1")
                         : db.prepare("SELECT id FROM runs WHERE label=?2 ORDER BY id DESC LIMIT 1 OFFSET ?1");
  s.bind(1, back);
  if (sel != "last") s.bind(2, sel);
  if (s.step()) return s.i64(0);
  throw std::runtime_error("no run matches '" + std::string(sel) + (back ? "~" + std::to_string(back) : "") + "'");
}

std::string sqlite_version() { return sqlite3_libversion(); }

}  // namespace wz
