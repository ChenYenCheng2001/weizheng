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
#include <cctype>
#include <optional>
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

// ---- Python: the function a sampled thread runs, read from outside while the thread is stopped ----
// CPython 3.13 and later keep _Py_DebugOffsets at the start of _PyRuntime (an export of pythonXY.dll) for tools like
// this one. Nothing is loaded into the process. The layout of that block changes with each minor version, so only the
// versions listed here are read; others keep the interpreter's own functions and a note says why.

struct PyLayout {  // where each offset is kept inside _Py_DebugOffsets
  unsigned minor;
  uint32_t interpreters_head, interp_next, threads_head, ts_next, current_frame, native_thread_id, previous, executable,
      owner, filename, qualname, firstlineno, ustate, ulength, uascii;
  uint8_t first_not_python;  // frame owners from here on are the interpreter's or the C stack's
};
constexpr PyLayout kPyLayouts[] = {
    {13, 40, 64, 72, 168, 184, 200, 232, 240, 264, 280, 296, 312, 544, 552, 560, 3},
    {14, 40, 64, 72, 192, 208, 224, 256, 264, 288, 320, 336, 352, 624, 632, 640, 3},
};
constexpr std::size_t kPyOffsetsSize = 648;

template <class T>
bool peek(HANDLE process, uint64_t address, T& out) {
  SIZE_T n = 0;
  return address && ReadProcessMemory(process, reinterpret_cast<const void*>(address), &out, sizeof out, &n) && n == sizeof out;
}

struct PyRuntime {
  bool ready = false;
  std::string note;  // why it is not read
  uint64_t runtime = 0;
  uint64_t interpreters_head = 0, interp_next = 0, threads_head = 0, ts_next = 0, current_frame = 0, native_thread_id = 0,
           previous = 0, executable = 0, owner = 0, filename = 0, qualname = 0, firstlineno = 0, ustate = 0, ulength = 0,
           uascii = 0;
  uint8_t first_not_python = 3;
  std::map<DWORD, uint64_t> tstate;      // thread id -> PyThreadState
  std::map<DWORD, int> not_python;       // thread id -> samples to skip before looking again
  std::map<uint64_t, std::string> code;  // code object -> key "file\x1fqualname\x1fline"
};

PyRuntime python_runtime(HANDLE process, uint64_t runtime) {
  PyRuntime py;
  unsigned char raw[kPyOffsetsSize] = {};
  SIZE_T n = 0;
  if (!ReadProcessMemory(process, reinterpret_cast<const void*>(runtime), raw, 24, &n) || n != 24 || std::memcmp(raw, "xdebugpy", 8) != 0) {
    py.note = "Python older than 3.13: hot functions are the interpreter's own; Python functions need CPython 3.13 or 3.14";
    return py;
  }
  uint64_t version = 0, free_threaded = 0;
  std::memcpy(&version, raw + 8, 8);
  std::memcpy(&free_threaded, raw + 16, 8);
  const unsigned major = static_cast<unsigned>(version >> 24 & 0xff), minor = static_cast<unsigned>(version >> 16 & 0xff);
  const std::string name = "Python " + std::to_string(major) + "." + std::to_string(minor);
  const PyLayout* layout = nullptr;
  for (const auto& l : kPyLayouts)
    if (major == 3 && l.minor == minor) layout = &l;
  if (!layout || free_threaded) {
    py.note = name + (free_threaded ? " without the GIL" : "") +
              ": hot functions are the interpreter's own; wz reads Python functions of CPython 3.13 and 3.14 with the GIL";
    return py;
  }
  if (!ReadProcessMemory(process, reinterpret_cast<const void*>(runtime), raw, sizeof raw, &n) || n != sizeof raw) {
    py.note = name + ": its debug offsets could not be read";
    return py;
  }
  auto at = [&](uint32_t off) {
    uint64_t v = 0;
    std::memcpy(&v, raw + off, 8);
    return v;
  };
  py.runtime = runtime;
  py.interpreters_head = at(layout->interpreters_head);
  py.interp_next = at(layout->interp_next);
  py.threads_head = at(layout->threads_head);
  py.ts_next = at(layout->ts_next);
  py.current_frame = at(layout->current_frame);
  py.native_thread_id = at(layout->native_thread_id);
  py.previous = at(layout->previous);
  py.executable = at(layout->executable);
  py.owner = at(layout->owner);
  py.filename = at(layout->filename);
  py.qualname = at(layout->qualname);
  py.firstlineno = at(layout->firstlineno);
  py.ustate = at(layout->ustate);
  py.ulength = at(layout->ulength);
  py.uascii = at(layout->uascii);
  py.first_not_python = layout->first_not_python;
  py.ready = true;
  return py;
}

// A str object as UTF-8; compact strings only, which code objects hold.
std::optional<std::string> py_text(HANDLE process, const PyRuntime& py, uint64_t object) {
  uint32_t state = 0;
  uint64_t length = 0;
  if (!peek(process, object + py.ustate, state) || !peek(process, object + py.ulength, length) || length > 4096) return std::nullopt;
  const unsigned kind = state >> 2 & 7, compact = state >> 5 & 1, ascii = state >> 6 & 1;
  if (!compact || (kind != 1 && kind != 2 && kind != 4)) return std::nullopt;
  const uint64_t data = object + py.uascii + (ascii ? 0 : 16);  // PyCompactUnicodeObject adds utf8_length and utf8
  std::vector<unsigned char> raw(static_cast<std::size_t>(length) * kind);
  SIZE_T n = 0;
  if (!raw.empty() && (!ReadProcessMemory(process, reinterpret_cast<const void*>(data), raw.data(), raw.size(), &n) || n != raw.size()))
    return std::nullopt;
  std::wstring wide;
  for (std::size_t i = 0; i < length; ++i) {
    uint32_t c = 0;
    std::memcpy(&c, raw.data() + i * kind, kind);
    if (c >= 0x10000) {
      c -= 0x10000;
      wide += static_cast<wchar_t>(0xD800 + (c >> 10));
      wide += static_cast<wchar_t>(0xDC00 + (c & 0x3FF));
    } else {
      wide += static_cast<wchar_t>(c);
    }
  }
  return utf8(wide);
}

// The code object of the innermost Python frame of a stopped thread, with its name read on first sight; 0 = none.
uint64_t python_code(HANDLE process, PyRuntime& py, DWORD tid) {
  if (auto skip = py.not_python.find(tid); skip != py.not_python.end() && skip->second-- > 0) return 0;
  uint64_t ts = 0;
  uint32_t id = 0;
  if (auto it = py.tstate.find(tid); it != py.tstate.end() && peek(process, it->second + py.native_thread_id, id) && id == tid) {
    ts = it->second;
  } else {
    py.tstate.erase(tid);
    uint64_t interp = 0;
    peek(process, py.runtime + py.interpreters_head, interp);
    for (int i = 0; interp && !ts && i < 64; ++i) {
      uint64_t t = 0;
      peek(process, interp + py.threads_head, t);
      for (int k = 0; t && k < 4096; ++k) {
        if (peek(process, t + py.native_thread_id, id) && id == tid) {
          ts = t;
          break;
        }
        if (!peek(process, t + py.ts_next, t)) break;
      }
      if (!peek(process, interp + py.interp_next, interp)) break;
    }
    if (!ts) {
      py.not_python[tid] = 50;  // a thread of its own, such as one of a library: look again later
      return 0;
    }
    py.tstate[tid] = ts;
    py.not_python.erase(tid);
  }
  uint64_t frame = 0;
  peek(process, ts + py.current_frame, frame);
  for (int i = 0; frame && i < 32; ++i) {
    uint8_t owner = 0;
    uint64_t code = 0;
    if (!peek(process, frame + py.owner, owner) || !peek(process, frame + py.executable, code)) return 0;
    code &= ~uint64_t{7};  // a tagged reference from 3.14 on
    if (owner < py.first_not_python && code) {
      if (!py.code.count(code)) {
        uint64_t file = 0, name = 0;
        int32_t line = 0;
        if (!peek(process, code + py.filename, file) || !peek(process, code + py.qualname, name) || !peek(process, code + py.firstlineno, line))
          return 0;
        const auto f = py_text(process, py, file), q = py_text(process, py, name);
        if (!f || !q) return 0;
        py.code[code] = *f + "\x1f" + *q + "\x1f" + std::to_string(line);
      }
      return code;
    }
    if (!peek(process, frame + py.previous, frame)) return 0;
  }
  return 0;
}

bool is_python_dll(const std::string& path) {
  std::string base = path.substr(path.find_last_of("\\/") + 1);
  for (auto& c : base) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (base.size() < 12 || base.compare(0, 7, "python3") != 0 || base.compare(base.size() - 4, 4, ".dll") != 0) return false;
  const std::string mid = base.substr(7, base.size() - 11);  // "13", "14t"
  return !mid.empty() && std::all_of(mid.begin(), mid.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) || c == 't'; });
}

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
  std::map<DWORD, PyRuntime> python;                     // pid, once its pythonXY.dll was sampled
  std::map<std::string, uint64_t> py_counts;             // "file\x1fqualname\x1fline"
  std::set<std::string> notes;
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
          // pythonXY.dll: find _PyRuntime among its exports, so that later samples can read the Python function.
          Module m;
          if (DWORD n = GetModuleFileNameExW(h, static_cast<HMODULE>(info.AllocationBase), name, 2048)) {
            m.file.assign(name, n);
            m.path = utf8(m.file);
          } else if (DWORD k = GetMappedFileNameW(h, info.AllocationBase, name, 2048)) {
            m.file = L"\\\\?\\GLOBALROOT" + std::wstring(name, k);
            m.path = utf8({name, k});
          }
          if (m.path.empty()) {
            base = 0;
          } else {
            if (is_python_dll(m.path) && !python.count(pid)) {
              const Image img = load_image(m.file);
              for (const auto& [rva, export_name] : img.exports)
                if (export_name == "_PyRuntime") python[pid] = python_runtime(h, base + rva);
              if (!python.count(pid)) python[pid].note = "Python: no _PyRuntime among the exports of " + m.path;
              if (!python[pid].ready) notes.insert(python[pid].note);
            }
            modules[{pid, base}] = std::move(m);
          }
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

  // The instruction pointer of a thread, and the code object of its Python function where there is one.
  std::pair<uint64_t, uint64_t> where(DWORD tid, const Thread& t) {
    if (SuspendThread(t.handle.get()) == static_cast<DWORD>(-1)) return {0, 0};
    alignas(16) CONTEXT c{};
    c.ContextFlags = CONTEXT_CONTROL;
    const BOOL ok = GetThreadContext(t.handle.get(), &c);
    uint64_t code = 0;
    if (ok)
      if (auto py = python.find(t.pid); py != python.end() && py->second.ready) code = python_code(process(t.pid), py->second, tid);
    ResumeThread(t.handle.get());
    if (!ok) return {0, 0};
#if defined(_M_ARM64) || defined(__aarch64__)
    return {c.Pc, code};
#else
    return {c.Rip, code};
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
    std::vector<std::pair<DWORD, Thread*>> due;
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
        due.push_back({tid, &t});
      }
      if (!due.empty())  // the timer only moves in steps of 0.5 ms
        for (const int64_t until = mono_ns() + static_cast<int64_t>(unit(random) * 500'000); mono_ns() < until;) {}
      for (const auto& [tid, t] : due) {
        const auto [ip, code] = where(tid, *t);
        if (code) {  // the Python function; the interpreter's own function under it is left out
          ++total;
          ++py_counts[python[t->pid].code[code]];
        } else if (ip) {
          attribute(t->pid, ip);
        }
      }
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

std::string demangle(const std::string& s) { return pretty(s); }  // CUDA kernel names (collectors/cuda.cpp)

void ThreadProfiler::finish(Output& out, std::vector<std::string>& notes, std::size_t max_nodes, const std::string& cwd) {
  stop();
  Impl& s = *impl_;
  for (const auto& n : s.notes) notes.push_back(n);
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
  for (const auto& [key, n] : s.py_counts) funcs[{"\x1fpython", key}] += n;  // file, qualname, first line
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
    NodeRef f;
    if (path == "\x1fpython") {
      const auto a = sym.find('\x1f'), b = sym.rfind('\x1f');
      const std::string file = sym.substr(0, a), qualname = sym.substr(a + 1, b - a - 1), line = sym.substr(b + 1);
      std::string base = file.substr(file.find_last_of("\\/") + 1);
      auto folded = [](std::string p) {  // Windows paths compare without case and with either slash
        for (auto& c : p) c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return p;
      };
      if (std::string dir = folded(cwd); !dir.empty()) {
        if (dir.back() != '/') dir += '/';
        if (const std::string full = folded(file); full.size() > dir.size() && full.compare(0, dir.size(), dir) == 0) {
          base = file.substr(dir.size());
          for (auto& c : base) c = c == '\\' ? '/' : c;
        }
      }
      f = {"function", "python:" + file + "!" + qualname + ":" + line};
      const NodeRef d{"dso", file};
      out.node(f, qualname + " (" + base + ":" + line + ")",
               json{{"dso", file}, {"symbol", qualname}, {"line", std::atoi(line.c_str())}, {"language", "python"}}.dump());
      out.node(d, base, json{{"path", file}}.dump());
      out.relations.push_back({f, d, "part_of", "code object of the innermost Python frame of the sampled thread"});
    } else {
      const std::string base = path.substr(path.find_last_of("\\/") + 1);
      f = {"function", path + "!" + sym};
      const NodeRef d{"dso", path};
      out.node(f, sym == kNoSymbol ? "[" + base + "] (no symbol)" : pretty(sym), json{{"dso", path}, {"symbol", sym}}.dump());
      out.node(d, base, json{{"path", path}}.dump());
      out.relations.push_back({f, d, "part_of", sym == kNoSymbol ? "address in image, no symbol" : "symbols of the image"});
    }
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
