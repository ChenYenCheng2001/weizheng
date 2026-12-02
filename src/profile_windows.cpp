// Windows CPU profile: sampled instruction pointers of running threads, resolved against PE images.

#include "observe_windows.hpp"

#include <dbghelp.h>
#include <psapi.h>
#include <tlhelp32.h>

#ifdef __GNUC__
#include <cxxabi.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <set>
#include <thread>

#include "clock.hpp"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace wz {
namespace {

// Each stop costs the thread 65-100 us (its core idles and has to wake): 6% at 1 ms, 2.6% at 4 ms, under 1% here.
constexpr double kSampleMs = 10;
constexpr const char* kNoSymbol = "?";  // samples inside an image without a symbol that covers them

// ---- PE images: function names from the COFF symbol table (MinGW), a local PDB (MSVC) or exports ----

class MappedFile {
 public:
  explicit MappedFile(const std::wstring& path) {
    UniqueHandle file{CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, 0, nullptr)};
    LARGE_INTEGER size{};
    if (file.get() == INVALID_HANDLE_VALUE || !GetFileSizeEx(file.get(), &size) || size.QuadPart == 0) return;
    UniqueHandle mapping{CreateFileMappingW(file.get(), nullptr, PAGE_READONLY, 0, 0, nullptr)};
    if (!mapping) return;
    data_ = static_cast<const char*>(MapViewOfFile(mapping.get(), FILE_MAP_READ, 0, 0, 0));
    if (data_) size_ = static_cast<std::size_t>(size.QuadPart);
  }
  ~MappedFile() {
    if (data_) UnmapViewOfFile(data_);
  }
  MappedFile(const MappedFile&) = delete;
  MappedFile& operator=(const MappedFile&) = delete;

  template <class T>
  bool read(std::size_t off, T& out) const {
    if (off > size_ || size_ - off < sizeof(T)) return false;
    std::memcpy(&out, data_ + off, sizeof(T));
    return true;
  }
  std::string text(std::size_t off, std::size_t max = 4096) const {
    std::string s;
    for (std::size_t i = off; i < size_ && s.size() < max && data_[i]; ++i) s += data_[i];
    return s;
  }

 private:
  const char* data_ = nullptr;
  std::size_t size_ = 0;
};

struct Image {
  std::map<uint32_t, std::string> symbols;                  // start rva -> name (COFF)
  std::map<uint32_t, std::string> exports;                  // start rva -> name
  std::vector<std::pair<uint32_t, uint32_t>> functions;     // [begin, end) from .pdata, sorted
  std::vector<std::pair<uint32_t, uint32_t>> code;          // executable sections
};

Image load_image(const std::wstring& path) {
  Image img;
  const MappedFile f(path);
  IMAGE_DOS_HEADER dos{};
  IMAGE_NT_HEADERS64 nt{};
  if (!f.read(0, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE) return img;
  const auto nt_off = static_cast<std::size_t>(dos.e_lfanew);
  if (!f.read(nt_off, nt) || nt.Signature != IMAGE_NT_SIGNATURE ||
      nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
    return img;
  std::vector<IMAGE_SECTION_HEADER> sections;
  const std::size_t sec_off = nt_off + 4 + sizeof(IMAGE_FILE_HEADER) + nt.FileHeader.SizeOfOptionalHeader;
  for (unsigned i = 0; i < nt.FileHeader.NumberOfSections; ++i) {
    IMAGE_SECTION_HEADER h{};
    if (!f.read(sec_off + i * sizeof h, h)) return img;
    sections.push_back(h);
    if (h.Characteristics & IMAGE_SCN_MEM_EXECUTE)
      img.code.push_back({h.VirtualAddress, h.VirtualAddress + std::max<uint32_t>(h.Misc.VirtualSize, h.SizeOfRawData)});
  }
  auto file_off = [&](uint32_t rva) -> std::optional<std::size_t> {
    for (const auto& h : sections)
      if (rva >= h.VirtualAddress && rva - h.VirtualAddress < h.SizeOfRawData)
        return std::size_t{h.PointerToRawData} + (rva - h.VirtualAddress);
    return std::nullopt;
  };

  // COFF symbol table (kept by MinGW unless stripped): code symbols only.
  const std::size_t sym_off = nt.FileHeader.PointerToSymbolTable;
  const uint32_t sym_n = nt.FileHeader.NumberOfSymbols;
  if (sym_off && sym_n) {
    const std::size_t strings = sym_off + std::size_t{sym_n} * IMAGE_SIZEOF_SYMBOL;
    for (uint32_t i = 0; i < sym_n; ++i) {
      unsigned char raw[IMAGE_SIZEOF_SYMBOL];
      if (!f.read(sym_off + std::size_t{i} * IMAGE_SIZEOF_SYMBOL, raw)) break;
      IMAGE_SYMBOL s{};
      std::memcpy(&s, raw, IMAGE_SIZEOF_SYMBOL);  // packed to 18 bytes in the file
      i += s.NumberOfAuxSymbols;
      if (s.SectionNumber < 1 || static_cast<std::size_t>(s.SectionNumber) > sections.size()) continue;
      const auto& sec = sections[static_cast<std::size_t>(s.SectionNumber - 1)];
      if (!(sec.Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
      if (!ISFCN(s.Type)) continue;
      std::string name;
      if (s.N.Name.Short) {
        name.assign(reinterpret_cast<const char*>(s.N.ShortName), strnlen(reinterpret_cast<const char*>(s.N.ShortName), 8));
      } else {
        name = f.text(strings + s.N.Name.Long);
      }
      if (!name.empty()) img.symbols.emplace(sec.VirtualAddress + s.Value, std::move(name));
    }
  }

  // Exports by name.
  const auto& dir = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
  IMAGE_EXPORT_DIRECTORY ex{};
  if (const auto off = dir.VirtualAddress ? file_off(dir.VirtualAddress) : std::nullopt; off && f.read(*off, ex)) {
    const auto names = file_off(ex.AddressOfNames), ords = file_off(ex.AddressOfNameOrdinals), funcs = file_off(ex.AddressOfFunctions);
    if (names && ords && funcs)
      for (DWORD i = 0; i < ex.NumberOfNames; ++i) {
        DWORD name_rva = 0, rva = 0;
        WORD ord = 0;
        if (!f.read(*names + i * sizeof name_rva, name_rva) || !f.read(*ords + i * sizeof ord, ord)) break;
        if (ord >= ex.NumberOfFunctions || !f.read(*funcs + ord * sizeof rva, rva)) continue;
        if (rva >= dir.VirtualAddress && rva < dir.VirtualAddress + dir.Size) continue;  // forwarder
        if (const auto at = file_off(name_rva)) img.exports.emplace(rva, f.text(*at, 512));
      }
  }

#if defined(_M_X64) || defined(__x86_64__)
  // Function ranges from the unwind table: they say where a symbol really ends.
  const auto& ed = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
  if (const auto off = ed.VirtualAddress ? file_off(ed.VirtualAddress) : std::nullopt) {
    for (DWORD i = 0; i < ed.Size / sizeof(RUNTIME_FUNCTION); ++i) {
      RUNTIME_FUNCTION rf{};
      if (!f.read(*off + i * sizeof rf, rf)) break;
      if (rf.BeginAddress < rf.EndAddress) img.functions.push_back({rf.BeginAddress, rf.EndAddress});
    }
    std::sort(img.functions.begin(), img.functions.end());
  }
#endif
  return img;
}

std::optional<std::pair<uint32_t, uint32_t>> function_range(const Image& img, uint32_t rva) {
  auto it = std::upper_bound(img.functions.begin(), img.functions.end(), std::pair{rva, UINT32_MAX});
  if (it == img.functions.begin()) return std::nullopt;
  --it;
  if (rva >= it->second) return std::nullopt;
  return *it;
}

std::string resolve(const Image& img, uint32_t rva) {
  const auto range = function_range(img, rva);
  if (!img.symbols.empty()) {
    auto it = img.symbols.upper_bound(rva);
    if (it != img.symbols.begin()) {
      --it;
      // Inside the symbol's own unwind range, or in a leaf function that has none.
      if (!range || it->first >= range->first) return it->second;
    }
  }
  if (range)
    if (auto it = img.exports.find(range->first); it != img.exports.end()) return it->second;
  if (auto it = img.exports.find(rva); it != img.exports.end()) return it->second;
  return kNoSymbol;
}

// A PDB next to the image (or where the linker left it). Never a symbol server.
class Pdb {
 public:
  Pdb() {
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_NO_PROMPTS | SYMOPT_IGNORE_NT_SYMPATH | SYMOPT_EXACT_SYMBOLS);
    ok_ = SymInitializeW(session(), L".", FALSE);
  }
  ~Pdb() {
    if (ok_) SymCleanup(session());
  }
  Pdb(const Pdb&) = delete;
  Pdb& operator=(const Pdb&) = delete;

  bool load(const std::wstring& path, uint64_t base) {  // base only has to be unique
    if (!ok_) return false;
    const auto slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) SymSetSearchPathW(session(), path.substr(0, slash).c_str());
    if (!SymLoadModuleExW(session(), nullptr, path.c_str(), nullptr, base, 0, nullptr, 0)) return false;
    IMAGEHLP_MODULEW64 info{};
    info.SizeOfStruct = sizeof info;
    return SymGetModuleInfoW64(session(), base, &info) && info.SymType == SymPdb;
  }
  std::string name(uint64_t address) {
    alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 1024] = {};
    auto* s = reinterpret_cast<SYMBOL_INFO*>(buffer);
    s->SizeOfStruct = sizeof(SYMBOL_INFO);
    s->MaxNameLen = 1024;
    DWORD64 displacement = 0;
    if (!SymFromAddr(session(), address, &displacement, s)) return kNoSymbol;
    if (s->Size && displacement >= s->Size) return kNoSymbol;
    return std::string(s->Name, std::min<std::size_t>(s->NameLen, 1023));
  }

 private:
  HANDLE session() { return this; }  // any unique value
  bool ok_ = false;
};

std::string pretty(const std::string& symbol) {
#ifdef __GNUC__
  int status = 0;
  char* p = abi::__cxa_demangle(symbol.c_str(), nullptr, nullptr, &status);
  if (status == 0 && p) {
    std::string s = p;
    std::free(p);
    return s;
  }
  std::free(p);
#endif
  return symbol;
}

struct Module {
  std::wstring file;  // openable path
  std::string path;   // shown
};

}  // namespace

struct ThreadProfiler::Impl {
  struct Thread {
    UniqueHandle handle;
    DWORD pid = 0;
    ULONG64 cycles = 0;
    double debt = 0;
    double due = 0;  // take a sample when debt reaches this
  };
  const RunProcesses* run = nullptr;
  std::atomic<bool> stopping{false};
  std::thread worker;
  std::map<DWORD, Thread> threads;
  std::map<DWORD, UniqueHandle> processes;
  std::map<std::pair<DWORD, uint64_t>, uint64_t> bases;  // (pid, page) -> image base, 0 = not an image
  std::map<std::pair<DWORD, uint64_t>, Module> modules;  // (pid, base)
  std::map<std::pair<std::string, uint32_t>, uint64_t> counts;  // (module path, rva)
  std::map<std::string, std::wstring> files;
  uint64_t total = 0, outside = 0;
  bool wow64 = false;

  void refresh() {
    const auto list = run->running();
    const std::set<DWORD> pids(list.begin(), list.end());
    if (pids.empty()) return;
    std::set<DWORD> live;
    auto found = [&](DWORD pid, DWORD tid, UniqueHandle h) {
      live.insert(tid);
      if (h && !threads.count(tid)) threads.emplace(tid, Thread{std::move(h), pid, 0, 0, 0});  // counts from its start
    };
    constexpr ACCESS_MASK kAccess = THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION;
    // Per-process enumeration takes microseconds. The documented snapshot lists every thread of the system
    // (23 ms for 4500 threads), which would stall sampling, so it is only the fallback.
    using NextThread = LONG(NTAPI*)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);
    static const auto next_thread = reinterpret_cast<NextThread>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtGetNextThread")));
    if (next_thread) {
      for (const DWORD pid : pids) {
        HANDLE p = process(pid);
        if (!p || is_wow64(pid)) continue;
        UniqueHandle at;
        for (HANDLE h = nullptr; next_thread(p, at.get(), kAccess, 0, 0, &h) == 0;) {
          const DWORD tid = GetThreadId(h);
          UniqueHandle keep;
          if (!threads.count(tid)) {
            HANDLE copy = nullptr;
            if (DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &copy, 0, FALSE, DUPLICATE_SAME_ACCESS)) keep.reset(copy);
          }
          found(pid, tid, std::move(keep));
          at.reset(h);
        }
      }
    } else {
      UniqueHandle snap{CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0)};
      if (snap.get() == INVALID_HANDLE_VALUE) return;
      THREADENTRY32 e{};
      e.dwSize = sizeof e;
      for (BOOL more = Thread32First(snap.get(), &e); more; more = Thread32Next(snap.get(), &e)) {
        if (!pids.count(e.th32OwnerProcessID) || is_wow64(e.th32OwnerProcessID)) continue;
        found(e.th32OwnerProcessID, e.th32ThreadID,
              UniqueHandle{threads.count(e.th32ThreadID) ? nullptr : OpenThread(kAccess, FALSE, e.th32ThreadID)});
      }
    }
    std::erase_if(threads, [&](const auto& t) { return !live.count(t.first); });
  }

  HANDLE process(DWORD pid) {
    auto it = processes.find(pid);
    if (it == processes.end())
      it = processes.emplace(pid, UniqueHandle{OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid)}).first;
    return it->second.get();
  }

  bool is_wow64(DWORD pid) {
    BOOL yes = FALSE;
    HANDLE h = process(pid);
    if (h && IsWow64Process(h, &yes) && yes) wow64 = true;
    return yes;
  }

  // Which file backs an address, asked of the live process. Cached per 64 KiB, the allocation granularity.
  void attribute(DWORD pid, uint64_t ip) {
    const std::pair key{pid, ip >> 16};
    auto it = bases.find(key);
    if (it == bases.end()) {
      uint64_t base = 0;
      MEMORY_BASIC_INFORMATION info{};
      HANDLE h = process(pid);
      if (h && VirtualQueryEx(h, reinterpret_cast<void*>(ip), &info, sizeof info) && info.Type == MEM_IMAGE) {
        base = reinterpret_cast<uint64_t>(info.AllocationBase);
        if (!modules.count({pid, base})) {
          wchar_t name[2048] = {};
          Module m;
          if (DWORD n = GetModuleFileNameExW(h, static_cast<HMODULE>(info.AllocationBase), name, 2048)) {
            m.file.assign(name, n);
            m.path = utf8(m.file);
          } else if (DWORD k = GetMappedFileNameW(h, info.AllocationBase, name, 2048)) {
            m.file = L"\\\\?\\GLOBALROOT" + std::wstring(name, k);
            m.path = utf8({name, k});
          }
          if (m.path.empty()) base = 0;
          else modules[{pid, base}] = std::move(m);
        }
      }
      it = bases.emplace(key, base).first;
    }
    ++total;
    if (!it->second) {
      ++outside;  // JIT code, or the process went away first
      return;
    }
    const Module& m = modules[{pid, it->second}];
    files.try_emplace(m.path, m.file);
    ++counts[{m.path, static_cast<uint32_t>(ip - it->second)}];
  }

  static uint64_t instruction_pointer(HANDLE thread) {
    if (SuspendThread(thread) == static_cast<DWORD>(-1)) return 0;
    alignas(16) CONTEXT c{};
    c.ContextFlags = CONTEXT_CONTROL;
    const BOOL ok = GetThreadContext(thread, &c);
    ResumeThread(thread);
    if (!ok) return 0;
#if defined(_M_ARM64) || defined(__aarch64__)
    return c.Pc;
#else
    return c.Rip;
#endif
  }

  void work() {
    const int64_t tsc0 = read_tsc(), ns0 = mono_ns();
    const auto hz = tsc_hz(tsc0, ns0);
    const double per_sample = hz ? *hz / 1000 * kSampleMs : 1;  // cycles; elsewhere any progress counts
    UniqueHandle timer{CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)};
    int64_t next_refresh = 0;
    // Random moments: a fixed period locks onto loops of a similar period and then sees one side of them too often.
    std::minstd_rand random(static_cast<unsigned>(ns0));
    std::uniform_real_distribution<double> unit(0, 1);
    std::vector<Thread*> due;
    while (!stopping) {
      if (const int64_t now = mono_ns(); now >= next_refresh) {
        refresh();
        next_refresh = now + 10'000'000;
      }
      due.clear();
      for (auto& [tid, t] : threads) {
        ULONG64 cycles = 0;
        if (!QueryThreadCycleTime(t.handle.get(), &cycles)) continue;
        t.debt = std::min(t.debt + static_cast<double>(cycles - t.cycles), 4 * per_sample);
        t.cycles = cycles;
        if (t.due == 0) t.due = per_sample * (0.5 + unit(random));
        if (t.debt < t.due) continue;
        t.debt -= t.due;
        t.due = per_sample * (0.5 + unit(random));  // one period on average
        due.push_back(&t);
      }
      if (!due.empty())  // the timer only moves in steps of 0.5 ms
        for (const int64_t until = mono_ns() + static_cast<int64_t>(unit(random) * 500'000); mono_ns() < until;) {}
      for (Thread* t : due)
        if (const uint64_t ip = instruction_pointer(t->handle.get())) attribute(t->pid, ip);
      LARGE_INTEGER wake{};
      wake.QuadPart = -5'000 - static_cast<LONGLONG>(unit(random) * 20'000);  // 0.5 to 2.5 ms, rounded up
      if (timer && SetWaitableTimer(timer.get(), &wake, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer.get(), 10);
      else Sleep(2);
    }
  }
};

ThreadProfiler::ThreadProfiler(const RunProcesses& processes) : impl_(std::make_unique<Impl>()) {
  impl_->run = &processes;
  impl_->worker = std::thread([s = impl_.get()] { s->work(); });
}

ThreadProfiler::~ThreadProfiler() { stop(); }

void ThreadProfiler::stop() {
  impl_->stopping = true;
  if (impl_->worker.joinable()) impl_->worker.join();
}

void ThreadProfiler::finish(Output& out, std::size_t max_nodes) {
  stop();
  Impl& s = *impl_;
  constexpr const char* kAll[] = {"instruction.profile.samples", "instruction.profile.self_ratio",
                                  "instruction.profile.unresolved_ratio"};
  if (s.total == 0) {
    for (const char* m : kAll)
      out.missing(m, s.wow64 ? Status::Unsupported : Status::Unknown,
                  s.wow64 ? "32-bit targets are not profiled" : "no samples (under about 10 ms of CPU time)");
    return;
  }
  Pdb pdb;
  std::map<std::string, Image> images;
  std::map<std::string, uint64_t> pdb_base;  // 0 = no PDB
  std::map<std::pair<std::string, std::string>, uint64_t> funcs;
  uint64_t unresolved = s.outside;
  for (const auto& [key, n] : s.counts) {
    const auto& [path, rva] = key;
    auto it = images.find(path);
    if (it == images.end()) {
      it = images.emplace(path, load_image(s.files[path])).first;
      const uint64_t base = 0x10000000000ull * (images.size() + 1);
      if (it->second.symbols.empty()) pdb_base[path] = pdb.load(s.files[path], base) ? base : 0;
    }
    std::string sym = kNoSymbol;
    if (const auto b = pdb_base.find(path); b != pdb_base.end() && b->second) sym = pdb.name(b->second + rva);
    if (sym == kNoSymbol) sym = resolve(it->second, rva);
    if (sym == kNoSymbol) unresolved += n;
    funcs[{path, sym}] += n;
  }
  const auto total = static_cast<double>(s.total);
  out.put("instruction.profile.samples", total);
  out.put("instruction.profile.unresolved_ratio", static_cast<double>(unresolved) / total);
  std::vector<std::pair<uint64_t, std::pair<std::string, std::string>>> ranked;
  for (auto& [k, n] : funcs) ranked.push_back({n, k});
  std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  uint64_t other = 0;
  for (std::size_t i = 0; i < ranked.size(); ++i) {
    const auto& [n, k] = ranked[i];
    if (i >= max_nodes) {
      other += n;
      continue;
    }
    const auto& [path, sym] = k;
    const std::string base = path.substr(path.find_last_of("\\/") + 1);
    const NodeRef f{"function", path + "!" + sym}, d{"dso", path};
    out.node(f, sym == kNoSymbol ? "[" + base + "] (no symbol)" : pretty(sym), json{{"dso", path}, {"symbol", sym}}.dump());
    out.node(d, base, json{{"path", path}}.dump());
    out.relations.push_back({f, d, "part_of", sym == kNoSymbol ? "address in image, no symbol" : "symbols of the image"});
    out.put("instruction.profile.samples", static_cast<double>(n), f);
    out.put("instruction.profile.self_ratio", static_cast<double>(n) / total, f);
  }
  if (other) {
    const NodeRef f{"function", "[other]"};
    out.node(f, "[other functions]");
    out.put("instruction.profile.samples", static_cast<double>(other), f);
    out.put("instruction.profile.self_ratio", static_cast<double>(other) / total, f);
  }
  if (ranked.empty()) out.missing("instruction.profile.self_ratio", Status::Unknown, "no sample inside an image");
}

}  // namespace wz
