// Instruction level: PMU counters (perf_event_open) and, as deep 'profile', task-clock
// sampling resolved to functions through each mapped ELF file's symbol table.

#include <cxxabi.h>
#include <elf.h>
#include <fcntl.h>
#include <linux/perf_event.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <map>
#include <memory>
#include <set>

#include "collector.hpp"

namespace wz {
namespace {

perf_event_attr base_attr(uint32_t type, uint64_t config) {
  perf_event_attr a{};
  a.size = sizeof a;
  a.type = type;
  a.config = config;
  a.disabled = 1;
  a.enable_on_exec = 1;
  a.inherit = 1;
  a.exclude_kernel = 1;  // unprivileged-safe and identical semantics on every host
  a.exclude_hv = 1;
  return a;
}

int perf_open(perf_event_attr& a, pid_t pid, int cpu = -1) {
  return static_cast<int>(syscall(SYS_perf_event_open, &a, pid, cpu, -1, PERF_FLAG_FD_CLOEXEC));
}

std::pair<Status, std::string> perf_failure(int err) {
  switch (err) {
    case EACCES:
    case EPERM: return {Status::Denied, "perf_event_open denied (kernel.perf_event_paranoid)"};
    case ENOENT:
    case ENODEV:
    case EOPNOTSUPP:
    case EINVAL: return {Status::Unsupported, "PMU event not available (not exposed by this CPU/VM)"};
    case ENOSYS: return {Status::Unsupported, "perf_event_open not available"};
    default: return {Status::Error, std::string("perf_event_open: ") + std::strerror(err)};
  }
}

// ---- PMU counters ----
enum Ev { kCycles, kInstr, kBranches, kBranchMiss, kCacheRef, kCacheMiss, kEvCount };
constexpr uint64_t kHw[kEvCount] = {PERF_COUNT_HW_CPU_CYCLES,          PERF_COUNT_HW_INSTRUCTIONS,
                                    PERF_COUNT_HW_BRANCH_INSTRUCTIONS, PERF_COUNT_HW_BRANCH_MISSES,
                                    PERF_COUNT_HW_CACHE_REFERENCES,    PERF_COUNT_HW_CACHE_MISSES};
constexpr std::string_view kInstrOwn[] = {"instruction.count",         "instruction.cycles",
                                          "instruction.ipc",           "instruction.branch.misses",
                                          "instruction.branch.miss_ratio", "instruction.cache.misses",
                                          "instruction.cache.miss_ratio"};

class InstructionCollector final : public Collector {
 public:
  std::string_view name() const override { return "instruction"; }
  std::span<const std::string_view> metrics() const override { return kInstrOwn; }
  ~InstructionCollector() override {
    for (int fd : fd_)
      if (fd >= 0) close(fd);
  }

  void start(const Context& ctx) override {
    for (int i = 0; i < kEvCount; ++i) {
      perf_event_attr a = base_attr(PERF_TYPE_HARDWARE, kHw[i]);
      a.read_format = PERF_FORMAT_TOTAL_TIME_ENABLED | PERF_FORMAT_TOTAL_TIME_RUNNING;
      fd_[i] = perf_open(a, ctx.root);
      err_[i] = fd_[i] < 0 ? errno : 0;
    }
  }

  void finish(const Context&, Output& out) override {
    struct Val {
      std::optional<double> v;
      Status st = Status::Ok;
      std::string reason;
    } val[kEvCount];
    for (int i = 0; i < kEvCount; ++i) {
      if (fd_[i] < 0) {
        auto [st, why] = perf_failure(err_[i]);
        val[i] = {std::nullopt, st, why};
        continue;
      }
      uint64_t r[3] = {};
      if (read(fd_[i], r, sizeof r) != static_cast<ssize_t>(sizeof r)) {
        val[i] = {std::nullopt, Status::Error, "counter read failed"};
      } else if (r[2] == 0) {
        val[i] = {std::nullopt, Status::Unknown, "counter never scheduled (PMU busy or target too short)"};
      } else {
        const double scale = static_cast<double>(r[1]) / static_cast<double>(r[2]);
        val[i] = {static_cast<double>(r[0]) * scale, Status::Ok,
                  scale > 1.0001 ? "multiplexed: counted " + std::to_string(static_cast<int>(100 / scale)) + "% of time, scaled" : ""};
      }
    }
    auto emit = [&](const char* m, const Val& v) {
      if (v.v) {
        out.put(m, *v.v);
        out.metrics.back().reason = v.reason;
      } else {
        out.missing(m, v.st, v.reason);
      }
    };
    auto ratio = [&](const char* m, const Val& num, const Val& den) {
      if (num.v && den.v && *den.v > 0) out.put(m, *num.v / *den.v);
      else out.missing(m, num.v ? den.st : num.st, "needs both counters: " + (num.v ? den.reason : num.reason));
    };
    emit("instruction.count", val[kInstr]);
    emit("instruction.cycles", val[kCycles]);
    ratio("instruction.ipc", val[kInstr], val[kCycles]);
    emit("instruction.branch.misses", val[kBranchMiss]);
    ratio("instruction.branch.miss_ratio", val[kBranchMiss], val[kBranches]);
    emit("instruction.cache.misses", val[kCacheMiss]);
    ratio("instruction.cache.miss_ratio", val[kCacheMiss], val[kCacheRef]);
  }

 private:
  int fd_[kEvCount] = {-1, -1, -1, -1, -1, -1};
  int err_[kEvCount] = {};
};

// ---- ELF symbolization ----
struct Sym {
  uint64_t addr, size;
  std::string name;
};
struct ElfInfo {
  struct Load {
    uint64_t off, vaddr, filesz;
  };
  std::vector<Load> loads;
  std::vector<Sym> syms;
  bool ok = false;
};

ElfInfo load_elf(const std::string& path) {
  ElfInfo info;
  const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return info;
  struct stat st {};
  if (fstat(fd, &st) != 0 || st.st_size < static_cast<off_t>(sizeof(Elf64_Ehdr))) {
    close(fd);
    return info;
  }
  const auto size = static_cast<std::size_t>(st.st_size);
  void* map = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
  close(fd);
  if (map == MAP_FAILED) return info;
  const auto* base = static_cast<const unsigned char*>(map);
  auto in_file = [&](uint64_t off, uint64_t len) { return off <= size && len <= size - off; };
  const auto* eh = reinterpret_cast<const Elf64_Ehdr*>(base);
  if (std::memcmp(eh->e_ident, ELFMAG, SELFMAG) == 0 && eh->e_ident[EI_CLASS] == ELFCLASS64 &&
      in_file(eh->e_phoff, uint64_t{eh->e_phnum} * sizeof(Elf64_Phdr)) &&
      in_file(eh->e_shoff, uint64_t{eh->e_shnum} * sizeof(Elf64_Shdr))) {
    const auto* ph = reinterpret_cast<const Elf64_Phdr*>(base + eh->e_phoff);
    for (int i = 0; i < eh->e_phnum; ++i)
      if (ph[i].p_type == PT_LOAD) info.loads.push_back({ph[i].p_offset, ph[i].p_vaddr, ph[i].p_filesz});
    const auto* sh = reinterpret_cast<const Elf64_Shdr*>(base + eh->e_shoff);
    for (uint32_t want : {uint32_t{SHT_SYMTAB}, uint32_t{SHT_DYNSYM}}) {
      for (int i = 0; i < eh->e_shnum && info.syms.empty(); ++i) {
        if (sh[i].sh_type != want || sh[i].sh_link >= eh->e_shnum) continue;
        const Elf64_Shdr& strs = sh[sh[i].sh_link];
        if (!in_file(sh[i].sh_offset, sh[i].sh_size) || !in_file(strs.sh_offset, strs.sh_size)) continue;
        const auto* sy = reinterpret_cast<const Elf64_Sym*>(base + sh[i].sh_offset);
        const auto* str = reinterpret_cast<const char*>(base + strs.sh_offset);
        for (std::size_t k = 0; k < sh[i].sh_size / sizeof(Elf64_Sym); ++k) {
          if (ELF64_ST_TYPE(sy[k].st_info) != STT_FUNC || sy[k].st_value == 0 || sy[k].st_shndx == SHN_UNDEF) continue;
          if (sy[k].st_name >= strs.sh_size) continue;
          info.syms.push_back({sy[k].st_value, sy[k].st_size, std::string(str + sy[k].st_name)});
        }
      }
      if (!info.syms.empty()) break;
    }
    std::sort(info.syms.begin(), info.syms.end(), [](const Sym& a, const Sym& b) { return a.addr < b.addr; });
    info.ok = true;
  }
  munmap(map, size);
  return info;
}

std::string demangle_sym(const std::string& s) {
  int status = 0;
  std::unique_ptr<char, void (*)(void*)> d(abi::__cxa_demangle(s.c_str(), nullptr, nullptr, &status), std::free);
  std::string r = status == 0 && d ? d.get() : s;
  if (r.size() > 200) r = r.substr(0, 197) + "...";
  return r;
}

struct Mapping {
  uint64_t start, end, off;
  std::string path;
};

std::vector<Mapping> read_maps(pid_t pid) {
  std::vector<Mapping> v;
  auto s = read_file("/proc/" + std::to_string(pid) + "/maps");
  if (!s) return v;
  std::istringstream in(*s);
  std::string line;
  while (std::getline(in, line)) {
    unsigned long long a, b, off;
    char perms[8] = {};
    int n = 0;
    if (std::sscanf(line.c_str(), "%llx-%llx %7s %llx %*s %*s %n", &a, &b, perms, &off, &n) < 4) continue;
    if (perms[2] != 'x') continue;
    std::string path = n > 0 && static_cast<std::size_t>(n) <= line.size() ? line.substr(static_cast<std::size_t>(n)) : "";
    v.push_back({a, b, off, path.empty() ? "[anon]" : path});
  }
  return v;
}

// ---- deep 'profile' ----
constexpr std::string_view kProfOwn[] = {"instruction.profile.samples", "instruction.profile.self_ratio",
                                         "instruction.profile.unresolved_ratio"};
constexpr std::size_t kRingPages = 32;  // per CPU; drained every interval
constexpr const char* kNoSymbol = "?";   // samples inside a mapped file without a covering symbol

class ProfileCollector final : public Collector {
 public:
  std::string_view name() const override { return "profile"; }  // shallow: overhead within noise
  std::span<const std::string_view> metrics() const override { return kProfOwn; }
  ~ProfileCollector() override {
    for (auto& r : rings_) {
      munmap(r.base, (kRingPages + 1) * page_);
      close(r.fd);
    }
  }

  // The kernel refuses mmap() of inherited per-task events (cpu == -1), so like `perf record`
  // we open one inherited event per CPU, each with its own ring buffer.
  void start(const Context& ctx) override {
    perf_event_attr a = base_attr(PERF_TYPE_SOFTWARE, PERF_COUNT_SW_TASK_CLOCK);
    a.sample_period = 1'000'000;  // ns of task clock -> 1 kHz per running thread
    a.sample_type = PERF_SAMPLE_IP | PERF_SAMPLE_TID;
    const long ncpu = sysconf(_SC_NPROCESSORS_CONF);
    for (int cpu = 0; cpu < ncpu; ++cpu) {
      const int fd = perf_open(a, ctx.root, cpu);
      if (fd < 0) {
        if (errno != ENODEV) err_ = errno;  // ENODEV: CPU offline
        continue;
      }
      void* base = mmap(nullptr, (kRingPages + 1) * page_, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
      if (base == MAP_FAILED) {
        err_ = errno;
        close(fd);
        continue;
      }
      rings_.push_back({fd, base});
    }
    if (!rings_.empty()) err_ = 0;
  }

  void sample(const Context& ctx, int64_t) override {
    if (rings_.empty()) return;
    for (auto& r : rings_) drain(r.base);
    if (ctx.final) return;
    for (const Proc& p : ctx.tree) {
      auto m = read_maps(p.pid);
      if (!m.empty()) maps_[p.pid] = std::move(m);
    }
  }

  void finish(const Context& ctx, Output& out) override {
    if (rings_.empty()) {
      auto [st, why] = perf_failure(err_);
      for (auto m : kProfOwn) out.missing(std::string(m), st, why);
      return;
    }
    for (auto& r : rings_) drain(r.base);
    if (total_ == 0) {
      for (auto m : kProfOwn)
        out.missing(std::string(m), Status::Unknown, "no samples (under 1 ms of user CPU, or sampling unavailable)");
      return;
    }
    std::map<std::string, ElfInfo> elf;
    std::map<std::pair<std::string, std::string>, uint64_t> funcs;  // (dso, symbol) -> samples
    uint64_t unresolved = 0, probe = 0;
    // wz's own probes are not the program's: libwz_*, and CUPTI where wz's CUDA probe loaded it (100k tiny kernels: 30%
    // of the samples, on CUPTI's thread).
    auto base_of = [](const std::string& path) { return std::string_view(path).substr(path.rfind('/') + 1); };
    std::set<pid_t> cuda_probe;
    for (const auto& [pid, maps] : maps_)
      for (const auto& x : maps)
        if (base_of(x.path).starts_with("libwz_cuda")) cuda_probe.insert(pid);
    for (const auto& [key, n] : counts_) {
      const auto& [pid, ip] = key;
      auto mit = maps_.find(static_cast<pid_t>(pid));
      if (mit == maps_.end()) {
        unresolved += n;
        continue;
      }
      const Mapping* m = nullptr;
      for (const auto& x : mit->second)
        if (ip >= x.start && ip < x.end) m = &x;
      if (!m) {
        unresolved += n;
        continue;
      }
      if (m->path[0] != '/') {
        funcs[{m->path, m->path}] += n;
        continue;
      }
      if (const auto b = base_of(m->path);
          b.starts_with("libwz_") || (b.starts_with("libcupti") && cuda_probe.count(static_cast<pid_t>(pid)))) {
        probe += n;
        continue;
      }
      auto it = elf.find(m->path);
      if (it == elf.end()) it = elf.emplace(m->path, load_elf(m->path)).first;
      const ElfInfo& e = it->second;
      const uint64_t foff = ip - m->start + m->off;
      uint64_t va = foff;
      for (const auto& l : e.loads)
        if (foff >= l.off && foff < l.off + l.filesz) va = foff - l.off + l.vaddr;
      auto s = std::upper_bound(e.syms.begin(), e.syms.end(), va, [](uint64_t v, const Sym& y) { return v < y.addr; });
      if (s == e.syms.begin() || va >= std::prev(s)->addr + std::max<uint64_t>(std::prev(s)->size, 1) ||
          std::prev(s)->size == 0) {
        unresolved += n;  // still counted as unresolved, but kept visible per mapped file
        funcs[{m->path, kNoSymbol}] += n;
        continue;
      }
      funcs[{m->path, std::prev(s)->name}] += n;
    }

    if (probe == total_) {
      for (auto m : kProfOwn) out.missing(std::string(m), Status::Unknown, "every sample was in wz's own probes");
      return;
    }
    const auto total = static_cast<double>(total_ - probe);
    out.put("instruction.profile.samples", total);
    std::string why;
    if (lost_) why = std::to_string(lost_) + " samples lost (ring buffer overflow)";
    if (probe)
      why += (why.empty() ? "" : "; ") + std::to_string(probe) + " more in wz's own probes (CUPTI for --deep=cuda), left out";
    out.metrics.back().reason = why;
    out.put("instruction.profile.unresolved_ratio", static_cast<double>(unresolved) / total);

    std::vector<std::pair<uint64_t, std::pair<std::string, std::string>>> ranked;
    for (auto& [k, n] : funcs) ranked.push_back({n, k});
    std::sort(ranked.begin(), ranked.end(), [](auto& a, auto& b) { return a.first > b.first; });
    uint64_t other = 0;
    for (std::size_t i = 0; i < ranked.size(); ++i) {
      const auto& [n, k] = ranked[i];
      if (i >= ctx.max_nodes) {
        other += n;
        continue;
      }
      const auto& [dso, sym] = k;
      const std::string base = dso.substr(dso.rfind('/') + 1);
      const NodeRef f{"function", dso + "!" + sym}, d{"dso", dso};
      out.node(f, sym == kNoSymbol ? "[" + base + "] (no symbol)" : demangle_sym(sym),
               nlohmann::json{{"dso", dso}, {"symbol", sym}}.dump());
      out.node(d, base, nlohmann::json{{"path", dso}}.dump());
      out.relations.push_back({f, d, "part_of", sym == kNoSymbol ? "address in mapped file, no symbol" : "symbol table of mapped file"});
      out.put("instruction.profile.samples", static_cast<double>(n), f);
      out.put("instruction.profile.self_ratio", static_cast<double>(n) / total, f);
    }
    if (other) {
      const NodeRef f{"function", "[other]"};
      out.node(f, "[other functions]");
      out.put("instruction.profile.samples", static_cast<double>(other), f);
      out.put("instruction.profile.self_ratio", static_cast<double>(other) / total, f);
    }
    if (ranked.empty()) out.missing("instruction.profile.self_ratio", Status::Unknown, "no sample inside a mapped file");
  }

 private:
  void copy_ring(const void* base, uint64_t pos, void* dst, std::size_t len) const {
    const auto* data = static_cast<const char*>(base) + page_;
    const std::size_t size = kRingPages * page_, off = pos % size, first = std::min(len, size - off);
    std::memcpy(dst, data + off, first);
    std::memcpy(static_cast<char*>(dst) + first, data, len - first);
  }

  void drain(void* base) {
    auto* meta = static_cast<perf_event_mmap_page*>(base);
    const uint64_t head = __atomic_load_n(&meta->data_head, __ATOMIC_ACQUIRE);
    uint64_t tail = meta->data_tail;
    while (tail < head) {
      perf_event_header h{};
      copy_ring(base, tail, &h, sizeof h);
      if (h.size < sizeof h) break;
      if (h.type == PERF_RECORD_SAMPLE && h.size >= sizeof h + 16) {
        struct {
          uint64_t ip;
          uint32_t pid, tid;
        } s{};
        copy_ring(base, tail + sizeof h, &s, sizeof s);
        ++counts_[{s.pid, s.ip}];
        ++total_;
      } else if (h.type == PERF_RECORD_LOST && h.size >= sizeof h + 16) {
        uint64_t l[2];
        copy_ring(base, tail + sizeof h, l, sizeof l);
        lost_ += l[1];
      }
      tail += h.size;
    }
    __atomic_store_n(&meta->data_tail, tail, __ATOMIC_RELEASE);
  }

  struct Ring {
    int fd;
    void* base;
  };
  std::size_t page_ = static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
  std::vector<Ring> rings_;
  int err_ = 0;
  std::map<std::pair<uint32_t, uint64_t>, uint64_t> counts_;
  std::map<pid_t, std::vector<Mapping>> maps_;
  uint64_t total_ = 0, lost_ = 0;
};

}  // namespace

std::string demangle(const std::string& s) { return demangle_sym(s); }
CollectorPtr make_instruction_collector() { return std::make_unique<InstructionCollector>(); }
CollectorPtr make_profile_collector() { return std::make_unique<ProfileCollector>(); }

}  // namespace wz
