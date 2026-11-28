#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

struct sqlite3;
struct sqlite3_stmt;

namespace wz {

class Stmt {
 public:
  Stmt(sqlite3* db, std::string_view sql);
  ~Stmt();
  Stmt(Stmt&& o) noexcept;
  Stmt(const Stmt&) = delete;
  Stmt& operator=(const Stmt&) = delete;
  Stmt& operator=(Stmt&&) = delete;

  Stmt& bind(int i, int64_t v);
  Stmt& bind(int i, int v) { return bind(i, static_cast<int64_t>(v)); }
  Stmt& bind(int i, double v);
  Stmt& bind(int i, std::string_view v);
  Stmt& bind(int i, const char* v) { return bind(i, std::string_view(v)); }
  Stmt& bind(int i, const std::string& v) { return bind(i, std::string_view(v)); }
  Stmt& bind(int i, std::nullopt_t);
  template <class T>
  Stmt& bind(int i, const std::optional<T>& v) {
    return v ? bind(i, *v) : bind(i, std::nullopt);
  }

  bool step();  // true while a row is available
  void reset();
  void run() { step(); reset(); }

  bool null(int c) const;
  int64_t i64(int c) const;
  double f64(int c) const;
  std::string text(int c) const;
  std::optional<double> opt_f64(int c) const;
  std::optional<int64_t> opt_i64(int c) const;
  int columns() const;
  int column_type(int c) const;  // SQLITE_INTEGER, SQLITE_FLOAT, SQLITE_TEXT, SQLITE_BLOB, SQLITE_NULL
  std::string column_name(int c) const;
  bool readonly() const;

 private:
  sqlite3* db_;
  sqlite3_stmt* s_ = nullptr;
};

class Db {
 public:
  // $WZ_DB, else ./.wz/wz.db
  static std::string default_path();

  // Read-write opens create the file, apply migrations and snapshot metric definitions.
  explicit Db(const std::string& path, bool readonly = false);
  ~Db();
  Db(const Db&) = delete;
  Db& operator=(const Db&) = delete;

  sqlite3* raw() const { return db_; }
  const std::string& path() const { return path_; }
  void exec(std::string_view sql);
  Stmt prepare(std::string_view sql) const { return Stmt(db_, sql); }
  int64_t last_id() const;
  int schema_version() const;

  class Tx {
   public:
    explicit Tx(Db& db);
    ~Tx();
    void commit();

   private:
    Db& db_;
    bool done_ = false;
  };

 private:
  void migrate();
  void sync_metric_defs();

  sqlite3* db_ = nullptr;
  std::string path_;
};

// Run selectors: "<id>", "last", "last~N", "<label>" (latest run with that label), "<label>~N".
int64_t resolve_run(const Db& db, std::string_view selector);

std::string sqlite_version();

}  // namespace wz
