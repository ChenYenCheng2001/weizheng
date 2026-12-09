// collect: run the target under the native collectors, then persist one run.

#ifdef __linux__
#include <dirent.h>
#include <unistd.h>
#endif
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <signal.h>
#include <sys/stat.h>
#include <time.h>
#endif

#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>

#include "clock.hpp"
#include "json_compare.hpp"
#include "metrics.hpp"
#include "ops.hpp"
#include "stats.hpp"
#include "types.hpp"
#ifdef __linux__
#include "collectors/collector.hpp"
#include "target.hpp"
extern char** environ;
#else
#include "native_run.hpp"
#ifdef _WIN32
#include "observe_windows.hpp"
#endif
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
    if (ok && (c >= 0x20 || c == '\n' || c == '\r' || c == '\t' || n > 1)) {  // keep CRLF (Windows) intact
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

// SHA-256 of a whole captured stream (FIPS 180-4), so output equality is evidence, not a tail guess.
struct Digest {
  std::optional<int64_t> bytes;
  std::string sha256;
};

Digest digest_of(const fs::path& path) {
  static constexpr uint32_t K[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
      0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
      0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
      0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
      0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
      0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
      0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
      0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  auto rotr = [](uint32_t x, int r) { return (x >> r) | (x << (32 - r)); };
  auto block = [&](const unsigned char* p) {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i)
      w[i] = uint32_t{p[4 * i]} << 24 | uint32_t{p[4 * i + 1]} << 16 | uint32_t{p[4 * i + 2]} << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; ++i) {
      const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], k = h[7];
    for (int i = 0; i < 64; ++i) {
      const uint32_t t1 = k + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
      const uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
      k = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e, h[5] += f, h[6] += g, h[7] += k;
  };
  std::ifstream in(path, std::ios::binary);
  if (!in) return {};
  unsigned char buf[64];
  uint64_t total = 0;
  std::size_t n = 0;
  for (;;) {
    in.read(reinterpret_cast<char*>(buf), 64);
    n = static_cast<std::size_t>(in.gcount());
    total += n;
    if (n < 64) break;
    block(buf);
  }
  unsigned char tail[128] = {};
  std::memcpy(tail, buf, n);
  tail[n] = 0x80;
  const std::size_t len = n + 9 <= 64 ? 64 : 128;
  for (int i = 0; i < 8; ++i) tail[len - 1 - static_cast<std::size_t>(i)] = static_cast<unsigned char>((total * 8) >> (8 * i));
  block(tail);
  if (len == 128) block(tail + 64);
  char hex[65];
  for (int i = 0; i < 8; ++i) std::snprintf(hex + 8 * i, 9, "%08x", h[i]);
  return {static_cast<int64_t>(total), hex};
}

// --ignore-output: the digest of a captured stream without the matching text. The stream, its own digest and its tail stay
// as they are. Only the first 1000 characters of a line are searched, so that std::regex cannot exhaust the stack.
Digest digest_without(const fs::path& path, const std::regex& ignore) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return {};
  fs::path filtered = path;
  filtered += ".compared";
  {
    std::ofstream out(filtered, std::ios::binary);
    for (std::string line; std::getline(in, line);) {
      const std::size_t n = std::min<std::size_t>(line.size(), 1000);
      out << std::regex_replace(line.substr(0, n), ignore, "") << line.substr(n);
      if (!in.eof()) out << '\n';
    }
  }
  return digest_of(filtered);
}

// --tee: what the target writes also reaches the caller, while it runs. The target writes to the same files as without it.
class Tee {
 public:
  Tee(bool on, const fs::path& out, const fs::path& err) {
    if (!on) return;
#ifdef _WIN32  // the same bytes: no second carriage return
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
#endif
    thread_ = std::thread([this, out, err] {
#ifndef _WIN32  // a caller that closes its pipe ends the copying, not wz
      sigset_t pipe;
      sigemptyset(&pipe);
      sigaddset(&pipe, SIGPIPE);
      pthread_sigmask(SIG_BLOCK, &pipe, nullptr);
#endif
      std::streamoff out_at = 0, err_at = 0;
      for (std::unique_lock lock(mutex_);;) {
        const bool last = done_.wait_for(lock, std::chrono::milliseconds(50), [this] { return finished_; });
        copy(out, out_at, stdout);
        copy(err, err_at, stderr);
        if (last) return;
      }
    });
  }
  ~Tee() { finish(); }
  void finish() {
    if (!thread_.joinable()) return;
    {
      const std::lock_guard lock(mutex_);
      finished_ = true;
    }
    done_.notify_one();
    thread_.join();
  }

 private:
  static void copy(const fs::path& from, std::streamoff& at, FILE* to) {
    std::ifstream in(from, std::ios::binary);
    if (!in || !in.seekg(at)) return;
    char buf[16384];
    while (in.read(buf, sizeof buf), in.gcount() > 0) {
      at += in.gcount();
      std::fwrite(buf, 1, static_cast<std::size_t>(in.gcount()), to);
    }
    std::fflush(to);
  }
  std::thread thread_;
  std::mutex mutex_;
  std::condition_variable done_;
  bool finished_ = false;
};

// CollectArgs::setup (e.g. a build) runs once before measuring, unobserved. A failure aborts the call
// with the command's own output, so a compile error costs one call instead of a separate build step.
json run_setup(const CollectArgs& a, double timeout_s, [[maybe_unused]] const Budget& b) {
  std::random_device rd;
  const fs::path dir = fs::temp_directory_path() / ("wz-setup-" + std::to_string(rd()) + std::to_string(rd()));
  fs::create_directories(dir);
  struct Rm {
    fs::path p;
    ~Rm() {
      std::error_code ec;
      fs::remove_all(p, ec);
    }
  } rm{dir};
  const fs::path out = dir / "stdout", err = dir / "stderr";
  const int64_t t0 = mono_ns();
  std::optional<int> code;
  std::string status = "ok", error;
#ifdef __linux__
  std::vector<std::string> envv;
  for (char** e = environ; e && *e; ++e) envv.emplace_back(*e);
  Target t(SpawnSpec{a.setup, a.cwd, envv, out.string(), err.string(), b.no_new_privs});
  try {
    t.release();
  } catch (const std::exception& e) {
    t.reap();
    throw std::runtime_error(std::string("setup: ") + e.what());
  }
  const int64_t deadline = timeout_s > 0 ? t0 + static_cast<int64_t>(timeout_s * 1e9) : INT64_MAX;
  while (!t.wait_exit(100'000'000)) {
    if (g_interrupted || mono_ns() >= deadline) {
      status = g_interrupted ? "interrupted" : "timeout";
      t.signal_group(SIGKILL);
      while (!t.wait_exit(1'000'000'000)) {}
      break;
    }
  }
  const ExitInfo ex = t.reap();
  code = ex.exit_code;
  if (status == "ok" && ex.term_signal) status = "killed by signal " + std::to_string(*ex.term_signal);
#else
  CollectArgs s = a;
  s.command = a.setup;
  const NativeExit ex = run_native(s, timeout_s, out, err);
  code = ex.exit_code;
  if (ex.status != "ok" && ex.status != "failed") status = ex.status;
  error = ex.error;
#endif
  json info = {{"command", a.setup}, {"wall_s", static_cast<double>(mono_ns() - t0) / 1e9}, {"exit_code", opt_json(code)}};
  if (status != "ok" || code.value_or(1) != 0) {
    std::string cmd;
    for (const auto& arg : a.setup) cmd += (cmd.empty() ? "" : " ") + arg;
    const std::string o = tail_of(out, 600), e = tail_of(err, 1400);
    throw std::runtime_error("setup `" + cmd + "` " + (status != "ok" ? status : "exited " + std::to_string(code.value_or(-1))) +
                             (error.empty() ? "" : ": " + error) + " (nothing was measured)\n" + o +
                             (o.empty() || o.back() == '\n' ? "" : "\n") + e);
  }
  return info;
}

#ifndef _WIN32
// CPU seconds the kernel accounts per wall second for one busy thread. 1.0 on bare metal; VMs can
// disagree (sched_clock vs clocksource: +10.4% measured on a WSL2 host), which inflates rusage
// CPU time and cores. Measured once per process; preemption only lowers it, so keep the max.
double cpu_clock_ratio() {
  static const double ratio = [] {
    auto now = [](clockid_t c) {
      timespec t{};
      clock_gettime(c, &t);
      return static_cast<double>(t.tv_sec) * 1e9 + static_cast<double>(t.tv_nsec);
    };
    double best = 0;
    volatile double x = 1;
    for (int i = 0; i < 3; ++i) {
      const double m0 = now(CLOCK_MONOTONIC), c0 = now(CLOCK_THREAD_CPUTIME_ID);
      while (now(CLOCK_MONOTONIC) - m0 < 10e6) x = x * 1.0000001;
      best = std::max(best, (now(CLOCK_THREAD_CPUTIME_ID) - c0) / (now(CLOCK_MONOTONIC) - m0));
    }
    return std::round(best * 1000) / 1000;
  }();
  return ratio;
}
#endif

// ---- one repetition ----
struct Rep {
  Output out;
  std::string status = "ok";
  std::optional<int> exit_code, term_signal;
  int64_t t0 = 0, wall_ns = 0;
  std::string stdout_tail, stderr_tail, error;
  std::vector<std::string> notes;
  Digest out_digest, err_digest, out_compared, err_compared;  // compared: without the text --ignore-output matches
};

void digest_output(Rep& rep, const CollectArgs& a, const fs::path& out, const fs::path& err) {
  rep.out_compared = rep.out_digest = digest_of(out);
  rep.err_compared = rep.err_digest = digest_of(err);
  if (a.ignore_output.empty()) return;
  const std::regex ignore(a.ignore_output);
  rep.out_compared = digest_without(out, ignore);
  rep.err_compared = digest_without(err, ignore);
}

#ifdef __APPLE__
constexpr bool kCanSample = false;
#else
constexpr bool kCanSample = true;
#endif

// --result: files the program writes. Digest of the whole file; JSON up to 256 KiB also by value.
constexpr std::size_t kMaxJsonResult = 256 * 1024;
struct ResultFile {
  std::string path;
  bool written = false;  // by this repetition, not left over
  Digest digest;
  json value;
  std::string why_not_json;
};
using Stamp = std::pair<int64_t, uint64_t>;  // last write in the file system's own resolution, size

std::optional<Stamp> stamp_of(const fs::path& p) {
#ifdef _WIN32  // libstdc++'s last_write_time is in seconds there
  WIN32_FILE_ATTRIBUTE_DATA d;
  if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d)) return std::nullopt;
  const auto join = [](DWORD high, DWORD low) { return static_cast<uint64_t>(high) << 32 | low; };
  return Stamp{static_cast<int64_t>(join(d.ftLastWriteTime.dwHighDateTime, d.ftLastWriteTime.dwLowDateTime)),
               join(d.nFileSizeHigh, d.nFileSizeLow)};
#else
  struct stat st;
  if (stat(p.c_str(), &st) != 0) return std::nullopt;
#ifdef __APPLE__
  const auto& t = st.st_mtimespec;
#else
  const auto& t = st.st_mtim;
#endif
  return Stamp{static_cast<int64_t>(t.tv_sec) * 1'000'000'000 + t.tv_nsec, static_cast<uint64_t>(st.st_size)};
#endif
}

fs::path result_path(const CollectArgs& a, const std::string& name) {
  return fs::path(std::u8string(a.cwd.begin(), a.cwd.end())) / fs::path(std::u8string(name.begin(), name.end()));
}

// File times come from a coarse clock (a tick: 1 to 16 ms). A program that writes the same bytes within the tick of the
// last write leaves time and size as they were, and the file looked left over. Wait until the clock has passed the
// newest of them; it costs a few ms, untimed, only when a result was written just before.
void wait_past(const std::vector<std::optional<Stamp>>& stamps) {
  int64_t newest = 0;
  for (const auto& s : stamps)
    if (s) newest = std::max(newest, s->first);
  if (newest == 0) return;
#ifdef _WIN32
  constexpr int64_t kMargin = 20 * 10'000;  // 100 ns units
  auto now = [] {
    FILETIME f;
    GetSystemTimePreciseAsFileTime(&f);
    return static_cast<int64_t>(static_cast<uint64_t>(f.dwHighDateTime) << 32 | f.dwLowDateTime);
  };
#else
  constexpr int64_t kMargin = 20'000'000;  // ns
  auto now = [] {
    timespec t{};
    clock_gettime(CLOCK_REALTIME, &t);
    return static_cast<int64_t>(t.tv_sec) * 1'000'000'000 + t.tv_nsec;
  };
#endif
  for (int i = 0; i < 40 && now() <= newest + kMargin; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

ResultFile read_result(const CollectArgs& a, const std::string& name, const std::optional<Stamp>& before) {
  ResultFile r;
  r.path = name;
  const fs::path p = result_path(a, name);
  const auto after = stamp_of(p);
  if (!after) return r;
  r.written = !before || *before != *after;
  r.digest = digest_of(p);
  if (!r.written || !r.digest.bytes) return r;
  if (static_cast<uint64_t>(*r.digest.bytes) > kMaxJsonResult) {
    r.why_not_json = "larger than 256 KiB, compared by its bytes";
    return r;
  }
  std::ifstream in(p, std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  if (json_depth(text) > kMaxJsonDepth) {
    r.why_not_json = "nested too deeply, compared by its bytes";
    return r;
  }
  r.value = json::parse(text, nullptr, false);
  if (r.value.is_discarded()) {
    r.value = json();
    r.why_not_json = "not JSON, compared by its bytes";
  }
  return r;
}

json to_json(const ResultFile& r) {
  return {{"path", r.path}, {"written", r.written}, {"bytes", opt_json(r.digest.bytes)},
          {"sha256", r.digest.sha256.empty() ? json() : json(r.digest.sha256)}, {"json", r.value}, {"why_not_json", r.why_not_json}};
}

bool is_on(std::string_view name, bool deep, const CollectArgs& a) {
  auto has = [](const std::vector<std::string>& v, std::string_view n) {
    return std::find(v.begin(), v.end(), n) != v.end();
  };
  if (has(a.skip, name)) return false;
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

  Tee tee(a.tee, ctx.probe_dir + "/stdout", ctx.probe_dir + "/stderr");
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
  tee.finish();  // before /proc/self/io is read

  ctx.final = true;
  refresh_tree(ctx);
  for (Collector* c : on) c->sample(ctx, rep.wall_ns);
  for (int i = 0; i < 3; ++i) ctx.self_io[i] = read_file("/proc/self/io").value_or("");
  const ExitInfo ex = target.reap();
  ctx.self_io[3] = read_file("/proc/self/io").value_or("");
  if (ex.reaper_io)  // the spawner reaped it, so its I/O went there
    for (int i = 0; i < 4; ++i) ctx.self_io[i] = (*ex.reaper_io)[static_cast<std::size_t>(i)];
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
  rep.notes.insert(rep.notes.end(), rep.out.notes.begin(), rep.out.notes.end());

  // Explicit unknowns: every registered metric ends with a value or a reason.
  std::set<std::string> emitted;
  for (const auto& m : rep.out.metrics) emitted.insert(m.metric);
  for (auto& c : all) {
    const bool enabled = std::find(on.begin(), on.end(), c.get()) != on.end();
    for (auto m : c->metrics()) {
      if (emitted.count(std::string(m))) continue;
      if (const std::string why = enabled || !c->deep() ? "" : c->unavailable(ctx); !why.empty())
        rep.out.missing(std::string(m), Status::Unsupported, why);
      else if (!enabled)
        rep.out.missing(std::string(m), Status::NotCollected,
                        c->deep() ? "deep collector off (--deep=" + std::string(c->name()) + ")"
                                  : "collector off (--only)");
      else
        rep.out.missing(std::string(m), Status::Unknown, "collector '" + std::string(c->name()) + "' emitted no value");
    }
  }

  rep.stdout_tail = tail_of(ctx.probe_dir + "/stdout", b.max_tail_bytes);
  rep.stderr_tail = tail_of(ctx.probe_dir + "/stderr", b.max_tail_bytes);
  digest_output(rep, a, ctx.probe_dir + "/stdout", ctx.probe_dir + "/stderr");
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

Rep run_once(const CollectArgs& a, const Budget& b, double timeout_s, int64_t interval_ns, json* env) {
  Rep rep;
  if (env) {
    (*env)["os"] = native_os;
#ifdef _WIN32
    describe_windows(*env);
    (*env)["cpu_time_scope"] = "target and all its descendants";
#else
    (*env)["cpu_time_scope"] = "target and descendants reaped by it";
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
  const auto settings = collector_settings(a);
  const NativeObserve observe{interval_ns, b.max_nodes_per_kind,
                              [&](std::string_view c) { return settings.value(std::string(c), true); }};
  Tee tee(a.tee, stdout_path, stderr_path);
  NativeExit result = run_native(a, timeout_s, stdout_path, stderr_path, &observe);
  tee.finish();
  rep.status = result.status;
  rep.exit_code = result.exit_code;
  rep.term_signal = result.signal;
  rep.t0 = result.started_ns;
  rep.wall_ns = result.wall_ns;
  rep.error = result.error;
  rep.notes = result.notes;
  rep.stdout_tail = tail_of(stdout_path, b.max_tail_bytes);
  rep.stderr_tail = tail_of(stderr_path, b.max_tail_bytes);
  digest_output(rep, a, stdout_path, stderr_path);
  const auto wall = static_cast<double>(rep.wall_ns) / 1e9;
  const auto cpu = result.user_s && result.system_s
                       ? std::optional<double>(*result.user_s + *result.system_s)
                       : std::nullopt;
  const std::map<std::string_view, std::optional<double>> observations{
      {"time.wall", wall}, {"time.cpu", cpu}, {"time.cpu.user", result.user_s},
      {"time.cpu.system", result.system_s}, {"memory.rss.peak", result.peak_rss_bytes},
      {"cpu.cores.mean", cpu && wall > 0 ? std::optional<double>(*cpu / wall) : std::nullopt}};
  std::set<std::string> observed_natively;
  if (rep.status != "error") {
    for (const auto& m : result.out.metrics) observed_natively.insert(m.metric);
    rep.out = std::move(result.out);
  }
  for (const auto& definition : kMetrics) {
    const std::string id(definition.id);
    if (observed_natively.count(id)) continue;
    const auto collector = metric_collector(id);
    const auto observed = observations.find(id);
    if (rep.status == "error")
      rep.out.missing(id, Status::Unknown, "target failed to start or complete measurement");
    else if (collector == "alloc" || collector == "cuda")
      rep.out.missing(id, Status::Unsupported, "deep collector '" + std::string(collector) + "' is Linux-only [via: wz on Linux or WSL]");
    else if (id != "time.wall" && !settings.value(std::string(collector), true))
      rep.out.missing(id, Status::NotCollected, "collector off (--only)");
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
      // A few repetitions can agree by chance; they are never more exact than the instrument.
      for (auto* v : vals)
        if (v->status == Status::Ok && v->error) m.error = std::max(*m.error, *v->error);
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

// Stopping a thread to see where it is changes how long the program takes, so with several repetitions hot functions come
// from one more that is not timed. Everything else of that one is dropped.
void take_profile(Output& out, std::optional<Rep>& sampled, const std::string& why_none) {
  constexpr std::string_view prefix = "instruction.profile.";
  std::erase_if(out.metrics, [&](const MetricValue& m) { return m.metric.starts_with(prefix); });
  if (!sampled || sampled->status != "ok") {
    for (const auto& d : kMetrics)
      if (d.id.starts_with(prefix)) out.missing(std::string(d.id), Status::Unknown, why_none);
    return;
  }
  for (auto& m : sampled->out.metrics)
    if (m.metric.starts_with(prefix)) out.metrics.push_back(std::move(m));
  for (auto& n : sampled->out.nodes)
    if (n.ref.kind == "function" || n.ref.kind == "dso") out.nodes.push_back(std::move(n));
  for (auto& r : sampled->out.relations)
    if (r.src.kind == "function") out.relations.push_back(std::move(r));
}

// A GPU program measured with --repeat gets its kernels and copies from the run for hot functions, which is not timed, so
// CUPTI's cost (2-9% in Stage 0) does not reach the times. Agents told of --deep=cuda did not ask for it (pilot, 0 of 10).
bool gpu_program(const Rep& r) {
  std::vector<MetricRow> rows;
  for (const auto& m : r.out.metrics)
    rows.push_back({m.metric, m.node.kind, m.node.key, "", m.value, m.error, std::string(to_string(m.status)), m.reason, m.samples});
  return target_uses_gpu(rows);
}

bool cuda_probe_available() {
#ifdef __linux__
  std::error_code ec;
  return fs::exists(probe_lib_dir() + "/libwz_cuda.so", ec);
#else
  return false;
#endif
}

void take_cuda(Output& out, Rep& sampled) {
  std::erase_if(out.metrics, [](const MetricValue& m) { return m.metric.starts_with("cuda."); });
  for (auto& m : sampled.out.metrics)
    if (m.metric.starts_with("cuda.")) out.metrics.push_back(std::move(m));
  for (auto& n : sampled.out.nodes)
    if (n.ref.kind == "kernel" || n.ref.kind == "memcpy") out.nodes.push_back(std::move(n));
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

// The latest successful run of exactly this command in this folder.
std::optional<int64_t> last_run_of(const Db& db, const CollectArgs& a) {
  Stmt s = db.prepare("SELECT max(id) FROM runs WHERE command=?1 AND cwd=?2 AND status='ok'");
  s.bind(1, json(a.command).dump()).bind(2, a.cwd);
  s.step();
  return s.opt_i64(0);
}

}  // namespace

json collect(Db& db, const CollectArgs& in, const Budget& b) {
  if (in.command.empty()) throw std::runtime_error("collect: missing command");
  CollectArgs a = in;
  try {
    const std::regex valid(a.ignore_output);
  } catch (const std::regex_error&) {
    throw std::runtime_error("ignore-output: not a regular expression: " + a.ignore_output);
  }
  std::vector<std::string> notes;
  const auto collectors = collector_settings(a);
  {
    for (const auto* list : {&a.deep, &a.only})
      for (const auto& n : *list)
        if (n != "all" && !collectors.contains(n)) throw std::runtime_error("unknown collector '" + n + "'");
  }
  if (!(a.rtol >= 0) || !(a.atol >= 0)) throw std::invalid_argument("collect: rtol and atol must not be negative");
  const double timeout = a.timeout_s > 0 ? clamp_noted(a.timeout_s, 0.001, b.max_seconds, "timeout_s", notes)
                                         : b.max_seconds;
  const bool automatic = a.repeat == 0;
  const int repeat = automatic ? b.max_repeat : static_cast<int>(clamp_noted(a.repeat, 1, b.max_repeat, "repeat", notes));
  const int interval_ms = static_cast<int>(clamp_noted(a.interval_ms, b.min_interval_ms, 60'000, "interval_ms", notes));
  std::error_code ec;
  const auto cwd = fs::absolute(a.cwd.empty() ? fs::current_path()
                                             : fs::path(std::u8string(a.cwd.begin(), a.cwd.end())), ec);
  if (ec || !fs::is_directory(cwd, ec)) throw std::runtime_error("collect: cwd is not a directory: " + a.cwd);
  const auto cwd_utf8 = cwd.u8string();
  a.cwd.assign(cwd_utf8.begin(), cwd_utf8.end());

  // Resolve the comparison run before this run exists, so "last" means the previous run.
  const std::optional<int64_t> compare_id =
      a.compare.empty() ? std::nullopt
      : a.compare == "same" ? last_run_of(db, a) : std::optional<int64_t>(resolve_run(db, a.compare));
  const json setup_info = a.setup.empty() ? json() : run_setup(a, timeout, b);

  const ClockCalibration cal = calibrate_clock();
  json env = json::object();
  env["wz_version"] = WZ_VERSION;
#ifndef _WIN32
  env["cpu_clock_ratio"] = cpu_clock_ratio();
#endif

  Stmt ins = db.prepare(
      "INSERT INTO runs(label,command,cwd,status,started_at_ns,mono_start_ns,clock_offset_ns,clock_error_ns,"
      "wz_version) VALUES(?1,?2,?3,'running',?4,?5,?6,?7,?8)");
  if (a.label.empty()) ins.bind(1, std::nullopt);
  else ins.bind(1, a.label);
  ins.bind(2, json(a.command).dump()).bind(3, a.cwd).bind(4, cal.real_ns).bind(5, cal.mono_ns);
  ins.bind(6, cal.offset_ns).bind(7, cal.error_ns).bind(8, WZ_VERSION);
  ins.run();
  const int64_t run = db.last_id();

  const bool sampling = kCanSample && is_on("profile", false, a), separate = sampling && repeat > 1;
  CollectArgs timed = a;
  if (separate) timed.skip = {"profile"};
  std::size_t other = 0;  // repetitions of the run to compare with
  if (compare_id)
    if (const Samples s = load_samples(db, *compare_id); s.count("time.wall")) other = s.at("time.wall").size();

  std::vector<std::vector<ResultFile>> results;  // per repetition
  auto before_run = [&] {
    std::vector<std::optional<Stamp>> s;
    for (const auto& name : a.results) s.push_back(stamp_of(result_path(a, name)));
    return s;
  };

  Samples samples;
  double seconds = 0;
  std::vector<Rep> reps;
  json rep_info = json::array();
  for (int i = 0; i < repeat && (i == 0 || !g_interrupted); ++i) {
    const auto before = before_run();
    wait_past(before);
    reps.push_back(run_once(timed, b, timeout, int64_t{interval_ms} * 1'000'000, i == 0 ? &env : nullptr));
    results.emplace_back();
    for (std::size_t k = 0; k < a.results.size(); ++k) results.back().push_back(read_result(a, a.results[k], before[k]));
    timed.tee = false;  // the output of one run, as without wz
    const Rep& r = reps.back();
    rep_info.push_back({{"status", r.status}, {"exit_code", opt_json(r.exit_code)},
                        {"term_signal", opt_json(r.term_signal)},
                        {"wall_s", static_cast<double>(r.wall_ns) / 1e9}});
    if (r.status == "error" || r.status == "interrupted") break;
    for (const auto& m : r.out.metrics)
      if (m.node == run_node() && m.value && std::find(std::begin(kDeciding), std::end(kDeciding), m.metric) != std::end(kDeciding))
        samples[m.metric].push_back(*m.value);
    seconds += static_cast<double>(r.wall_ns) / 1e9;
    if (automatic && (r.status != "ok" || enough(reps.size(), seconds, other))) break;
  }
  std::erase_if(samples, [&](const auto& s) { return s.second.size() != reps.size(); });  // all repetitions or none
  const Rep& last = reps.back();
  std::string status = "ok";
  for (const Rep& r : reps)
    if (r.status != "ok") {
      status = r.status;
      break;
    }
  std::optional<Rep> sampled;
  std::string why_no_profile = "no repetition for hot functions: the timed ones ended with status " + status;
  bool auto_cuda = false;
  if (separate && status == "ok" && !g_interrupted) {
    CollectArgs s = a;
    s.only = {"profile"};
    s.deep.clear();
    s.tee = false;
    // not when collectors were chosen (--only, --skip cuda) or --deep=cuda already timed it
    auto_cuda = a.only.empty() && std::find(a.skip.begin(), a.skip.end(), "cuda") == a.skip.end() &&
                !is_on("cuda", true, a) && cuda_probe_available() && gpu_program(last);
    if (auto_cuda) s.deep = {"cuda"};
    sampled = run_once(s, b, timeout, int64_t{interval_ms} * 1'000'000, nullptr);
    if (sampled->status != "ok") {
      why_no_profile = "the repetition for hot functions ended with status " + sampled->status;
      notes.push_back(why_no_profile + "; it is not timed");
      auto_cuda = false;
    } else if (auto_cuda && std::any_of(sampled->out.metrics.begin(), sampled->out.metrics.end(), [](const MetricValue& m) {
                 return m.metric == "cuda.kernel.count" && m.status == Status::Ok;
               })) {
      notes.push_back("CUDA kernels and copies are from the repetition for hot functions, which is not timed");
    }
  }
  for (const Rep& r : reps)
    for (const auto& n : r.notes)
      if (std::find(notes.begin(), notes.end(), n) == notes.end()) notes.push_back(n);
  if (sampled)  // e.g. why its hot functions are the interpreter's
    for (const auto& n : sampled->notes)
      if (std::find(notes.begin(), notes.end(), n) == notes.end()) notes.push_back(n);
  const std::string error = last.error;
  const auto exit_code = last.exit_code;
  const auto term_signal = last.term_signal;
  const int64_t t0_last = last.t0, t0_first = reps.front().t0, wall_last = last.wall_ns;
  const std::string out_tail = last.stdout_tail, err_tail = last.stderr_tail;
  const Digest out_digest = last.out_digest, err_digest = last.err_digest;
  for (const Rep& r : reps)
    if (r.out_compared.sha256 != last.out_compared.sha256) {
      notes.push_back("stdout differs across repetitions (stored digest is the last repetition's)");
      break;
    }

  Output out = merge(reps);
  if (separate) take_profile(out, sampled, why_no_profile);
  if (auto_cuda) take_cuda(out, *sampled);
  const std::size_t dropped = cap_events(out.events, b.max_events);

  json cond = {{"interval_ms", interval_ms}, {"timeout_s", timeout},     {"repeat", reps.size()},
               {"collectors", collectors},   {"user_space_only", true},  {"repetitions", rep_info},
               {"events_from_repetition", reps.size()}, {"events_dropped", dropped},
               {"no_new_privs", b.no_new_privs},         {"notes", notes}};
#ifndef __linux__
  cond["no_new_privs"] = false;
#endif
  cond["samples"] = samples;
  json result_list = json::array();
  for (std::size_t k = 0; k < a.results.size(); ++k) {
    const ResultFile& r = results.back()[k];
    result_list.push_back(to_json(r));
    if (!r.written) notes.push_back("result file '" + r.path + "' was not written by this run");
    else if (std::any_of(results.begin(), results.end(), [&](const auto& x) { return x[k].digest.sha256 != r.digest.sha256; }))
      notes.push_back("result file '" + r.path + "' differs across repetitions (stored: the last timed one)");
  }
  cond["notes"] = notes;
  if (!a.results.empty()) cond["results"] = result_list;
  cond["sampling"] = separate ? "separate" : sampling ? "timed" : "off";  // was the time taken while sampling?
  if (!a.ignore_output.empty())
    cond["output_compared"] = {{"ignore", a.ignore_output}, {"stdout", last.out_compared.sha256}, {"stderr", last.err_compared.sha256}};
  if (!error.empty()) cond["error"] = error;
  if (!setup_info.is_null()) cond["setup"] = setup_info;

  {
    Db::Tx tx(db);
    persist(db, run, out);
    Stmt up = db.prepare(
        "UPDATE runs SET status=?2, exit_code=?3, term_signal=?4, ended_at_ns=?5, started_at_ns=?6, "
        "mono_start_ns=?7, env=?8, conditions=?9, stdout_tail=?10, stderr_tail=?11, stdout_bytes=?12, "
        "stdout_sha256=?13, stderr_bytes=?14, stderr_sha256=?15 WHERE id=?1");
    up.bind(1, run).bind(2, status).bind(3, exit_code).bind(4, term_signal);
    up.bind(5, cal.offset_ns + t0_last + wall_last).bind(6, cal.offset_ns + t0_first).bind(7, t0_last);
    up.bind(8, env.dump(-1, ' ', false, json::error_handler_t::replace));
    up.bind(9, cond.dump(-1, ' ', false, json::error_handler_t::replace));
    up.bind(10, out_tail).bind(11, err_tail);
    up.bind(12, out_digest.bytes).bind(14, err_digest.bytes);
    if (out_digest.bytes) up.bind(13, out_digest.sha256);
    if (err_digest.bytes) up.bind(15, err_digest.sha256);
    up.run();
    tx.commit();
  }

  json j = {{"view", "collect"}, {"run", run}, {"status", status}, {"exit_code", opt_json(exit_code)},
            {"term_signal", opt_json(term_signal)}, {"repeat", reps.size()}, {"notes", notes}};
  if (!error.empty()) j["error"] = error;
  if (!result_list.empty()) {
    j["results"] = result_list;
    for (auto& r : j["results"]) r.erase("json");
  }
  QueryArgs q;
  q.run = std::to_string(run);
  j["summary"] = query(db, q, b);
  if (compare_id) {  // collect + diff in one call: the usual next step of an optimization loop
    DiffArgs d;
    d.a = std::to_string(*compare_id);
    d.b = std::to_string(run);
    d.rtol = a.rtol;
    d.atol = a.atol;
    j["diff"] = diff(db, d, b);
  }
  return j;
}

std::string render_collect(const json& j) {
  std::string s;
  for (const auto& n : j["notes"]) s += "note: " + n.get<std::string>() + "\n";
  if (j.contains("error")) s += "error: " + j["error"].get<std::string>() + "\n";
  s += render_query(j["summary"]);
  if (j.contains("diff")) s += render_diff(j["diff"]);
  return s;
}

// `wz run`: only what replaces `time` + output check + comparison. Everything else stays one query away.
std::string render_collect_brief(const json& j) {
  std::string s;
  for (const auto& n : j["notes"]) s += "note: " + n.get<std::string>() + "\n";
  if (j.contains("error")) s += "error: " + j["error"].get<std::string>() + "\n";
  std::istringstream sum(render_query(j["summary"]));
  for (std::string line; std::getline(sum, line);) {
    std::istringstream w(line);
    std::string first, second;
    w >> first >> second;
    const bool core = first == "time" || first == "cpu" || first == "memory";
    const bool severe = !second.empty() && second.back() == '%' && std::atof(second.c_str()) >= 10;  // e.g. "gpu 25%"
    if (first == "run" || first == "stdout" || first == "!" || first == "hot" || first == "kernels" || core || severe)
      s += line + "\n";
  }
  // A program that uses the GPU: its hot functions are the CPU's (often the CUDA driver, waiting), not the GPU's.
  const json& sm = j["summary"];
  bool gpu_used = false, cuda_off = false;
  for (const auto& g : sm["groups"]) gpu_used = gpu_used || (g["group"] == "gpu" && !g.contains("attribution"));
  for (const auto& o : sm["off"]) cuda_off = cuda_off || o == "cuda";
  if (gpu_used && cuda_off) s += "? cuda.* not collected: which kernels and copies take the GPU's time -> --deep=cuda\n";
  // An unknown among the numbers shown above (or why there is no hot line) matters; the others are counted.
  int hidden_unknowns = 0;
  for (const auto& u : sm["unknown"]) {
    std::string ids;
    for (const char* m : {"time.wall", "time.cpu", "cpu.cores.mean", "memory.rss.peak", "instruction.profile.samples"})
      for (const auto& id : u["metrics"])
        if (id == m || id == std::string(group_of(m)) + ".*") ids += (ids.empty() ? "" : ",") + std::string(m);
    bool cuda = false;  // why this wz cannot show the GPU's side (e.g. built without CUPTI), for a GPU program
    for (const auto& id : u["metrics"]) cuda = cuda || id.get<std::string>().rfind("cuda.", 0) == 0;
    if (ids.empty() && gpu_used && cuda && !sm.contains("gpu_work")) {
      s += "? cuda.* " + u["status"].get<std::string>() + ": " + u["reason"].get<std::string>() +
           (u.contains("via") ? " -> " + u["via"].get<std::string>() : "") + "\n";
      continue;
    }
    if (ids.empty()) ++hidden_unknowns;
    else s += "? " + ids + " " + u["status"].get<std::string>() + ": " + u["reason"].get<std::string>() + "\n";
  }
  if (hidden_unknowns)
    s += "? " + std::to_string(hidden_unknowns) + " more unknown line(s): wz query " +
         std::to_string(j["run"].get<int64_t>()) + "\n";
  if (j.contains("results") && !j.contains("diff"))
    for (const auto& r : j["results"])
      if (!r["sha256"].is_null())
        s += "result " + r["path"].get<std::string>() + ": " + std::to_string(r["bytes"].get<int64_t>()) + " B sha256 " +
             r["sha256"].get<std::string>().substr(0, 12) + (r["written"].get<bool>() ? "" : " (not written by this run)") + "\n";
  if (!j.contains("diff")) return s;
  // What decides first, changed or not; then what else got worse (up to 3). The rest stays one diff away.
  const json& df = j["diff"];
  std::string rows;
  std::set<std::string> shown;
  for (const auto& c : df["headline"]) {
    rows += render_change(c);
    shown.insert(c["metric"].get<std::string>());
  }
  int worse = 0, hidden = 0;
  for (const auto& c : df["changes"]) {
    if (c["node"] == "run" && shown.count(c["metric"].get<std::string>())) continue;
    if (c["class"] == "worse" && worse++ < 3) rows += render_change(c);
    else if (c["class"] != "changed") ++hidden;
  }
  std::istringstream d(render_diff(df));
  for (std::string line; std::getline(d, line);) {
    if (line.rfind("diff ", 0) == 0) s += line + "\n" + rows;
    if (line.rfind("verdict:", 0) == 0 || line.rfind("context:", 0) == 0 || line.rfind("stdout:", 0) == 0 ||
        line.rfind("stderr:", 0) == 0 || line.rfind("result ", 0) == 0)
      s += line + "\n";
  }
  if (hidden)
    s += "... " + std::to_string(hidden) + " more change(s): wz diff " + std::to_string(df["a"]["id"].get<int64_t>()) +
         " " + std::to_string(df["b"]["id"].get<int64_t>()) + "\n";
  return s;
}

}  // namespace wz
