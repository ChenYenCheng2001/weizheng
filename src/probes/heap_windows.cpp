// Windows heap probe (deep 'alloc'). wz starts the target with this DLL added to its import table (Detours), so it is
// loaded before the program's own code runs. It hooks RtlAllocateHeap, RtlReAllocateHeap and RtlFreeHeap, through which
// malloc, new and HeapAlloc go. Sizes are what the heap reports for a block (RtlSizeHeap), as malloc_usable_size on Linux.
//
// The counters live in a file mapping of WZ_PROBE_DIR\alloc.<pid>, so the file holds them however the process ends:
// some runtimes end a process without telling its DLLs (mcfgthread, TerminateProcess), and a summary written at exit
// would then be lost. The hooks never allocate.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>

#include "detours.h"

namespace {

// The layout wz reads (collectors/alloc.cpp): little-endian, 8-byte fields.
struct Shared {
  char magic[8];  // "wzalloc1"
  volatile LONG64 pid, count, bytes, frees, live_peak, live, hooked, hook_error;
  volatile LONG64 bucket[64];
};

using Alloc = PVOID(NTAPI*)(PVOID, ULONG, SIZE_T);
using Free = BOOLEAN(NTAPI*)(PVOID, ULONG, PVOID);
using ReAlloc = PVOID(NTAPI*)(PVOID, ULONG, PVOID, SIZE_T);
using Size = SIZE_T(NTAPI*)(PVOID, ULONG, LPCVOID);

Alloc real_alloc = nullptr;
Free real_free = nullptr;
ReAlloc real_realloc = nullptr;
Size real_size = nullptr;

Shared g_unmapped;  // where the counts go when there is no file
Shared* g = &g_unmapped;
bool g_hooked = false;

int bucket_of(unsigned long long n) {
  int b = 0;
  for (unsigned long long v = n > 1 ? n - 1 : 0; v; v >>= 1) ++b;
  return b;
}

void on_alloc(SIZE_T n) {
  InterlockedIncrement64(&g->count);
  InterlockedExchangeAdd64(&g->bytes, static_cast<LONG64>(n));
  const LONG64 live = InterlockedExchangeAdd64(&g->live, static_cast<LONG64>(n)) + static_cast<LONG64>(n);
  for (LONG64 peak = g->live_peak; live > peak;) {
    const LONG64 seen = InterlockedCompareExchange64(&g->live_peak, live, peak);
    if (seen == peak) break;
    peak = seen;
  }
  const int b = bucket_of(n);
  InterlockedIncrement64(&g->bucket[b < 63 ? b : 63]);
}

void on_free(SIZE_T n) {
  InterlockedIncrement64(&g->frees);
  InterlockedExchangeAdd64(&g->live, -static_cast<LONG64>(n));
}

SIZE_T block_size(PVOID heap, LPCVOID p) {
  const SIZE_T n = real_size(heap, 0, p);
  return n == static_cast<SIZE_T>(-1) ? 0 : n;
}

PVOID NTAPI hook_alloc(PVOID heap, ULONG flags, SIZE_T n) {
  PVOID p = real_alloc(heap, flags, n);
  if (p) on_alloc(block_size(heap, p));
  return p;
}

BOOLEAN NTAPI hook_free(PVOID heap, ULONG flags, PVOID p) {
  if (p) on_free(block_size(heap, p));
  return real_free(heap, flags, p);
}

PVOID NTAPI hook_realloc(PVOID heap, ULONG flags, PVOID p, SIZE_T n) {
  const SIZE_T old = p ? block_size(heap, p) : 0;
  PVOID q = real_realloc(heap, flags, p, n);
  if (q) {
    if (p) on_free(old);
    on_alloc(block_size(heap, q));
  }
  return q;
}

// WZ_PROBE_DIR\alloc.<pid>, mapped; nothing when the variable or the file is missing.
void map_counters() {
  wchar_t path[1100];
  const DWORD n = GetEnvironmentVariableW(L"WZ_PROBE_DIR", path, 1024);
  if (!n || n >= 1024) return;
  int i = static_cast<int>(n);
  for (const wchar_t* s = L"\\alloc."; *s; ++s) path[i++] = *s;
  wchar_t digits[16];
  int k = 0;
  for (DWORD pid = GetCurrentProcessId(); pid || !k; pid /= 10) digits[k++] = static_cast<wchar_t>(L'0' + pid % 10);
  while (k) path[i++] = digits[--k];
  path[i] = 0;
  const HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return;
  const HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READWRITE, 0, sizeof(Shared), nullptr);
  void* view = mapping ? MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(Shared)) : nullptr;
  if (mapping) CloseHandle(mapping);  // the view keeps the mapping, and the mapping the file
  CloseHandle(file);
  if (!view) return;
  g = static_cast<Shared*>(view);
  g->pid = GetCurrentProcessId();
  const char magic[8] = {'w', 'z', 'a', 'l', 'l', 'o', 'c', '1'};
  for (int j = 0; j < 8; ++j) g->magic[j] = magic[j];  // last: a reader takes the file as complete only with it
}

void hook() {
  const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
  if (ntdll) {
    real_alloc = reinterpret_cast<Alloc>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlAllocateHeap")));
    real_free = reinterpret_cast<Free>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlFreeHeap")));
    real_realloc = reinterpret_cast<ReAlloc>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlReAllocateHeap")));
    real_size = reinterpret_cast<Size>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlSizeHeap")));
  }
  if (!real_alloc || !real_free || !real_realloc || !real_size) {
    g->hook_error = ERROR_PROC_NOT_FOUND;
    return;
  }
  DetourTransactionBegin();
  DetourUpdateThread(GetCurrentThread());
  DetourAttach(reinterpret_cast<PVOID*>(&real_alloc), reinterpret_cast<PVOID>(hook_alloc));
  DetourAttach(reinterpret_cast<PVOID*>(&real_free), reinterpret_cast<PVOID>(hook_free));
  DetourAttach(reinterpret_cast<PVOID*>(&real_realloc), reinterpret_cast<PVOID>(hook_realloc));
  g->hook_error = DetourTransactionCommit();
  g_hooked = g->hook_error == NO_ERROR;
  g->hooked = g_hooked ? 1 : 0;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE, DWORD why, LPVOID reserved) {
  if (DetourIsHelperProcess()) return TRUE;
  if (why == DLL_PROCESS_ATTACH) {
    DetourRestoreAfterWith();  // the import table as the program had it
    map_counters();
    hook();
  } else if (why == DLL_PROCESS_DETACH && !reserved && g_hooked) {  // unloaded while the process goes on
    DetourTransactionBegin();
    DetourUpdateThread(GetCurrentThread());
    DetourDetach(reinterpret_cast<PVOID*>(&real_alloc), reinterpret_cast<PVOID>(hook_alloc));
    DetourDetach(reinterpret_cast<PVOID*>(&real_free), reinterpret_cast<PVOID>(hook_free));
    DetourDetach(reinterpret_cast<PVOID*>(&real_realloc), reinterpret_cast<PVOID>(hook_realloc));
    DetourTransactionCommit();
    g = &g_unmapped;
  }
  return TRUE;
}
