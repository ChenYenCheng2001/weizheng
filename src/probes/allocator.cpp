// LD_PRELOAD heap probe (glibc). Forwards to __libc_* so there is no dlsym bootstrap,
// counts with relaxed atomics, and writes one summary file per process at exit.
// Deliberately free of libstdc++ runtime dependencies (linked as C, no exceptions/RTTI).

#include <fcntl.h>
#include <malloc.h>
#include <pthread.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
void* __libc_malloc(size_t);
void __libc_free(void*);
void* __libc_calloc(size_t, size_t);
void* __libc_realloc(void*, size_t);
void* __libc_memalign(size_t, size_t);
}

namespace {

constexpr auto R = std::memory_order_relaxed;
std::atomic<unsigned long long> g_count{0}, g_bytes{0}, g_frees{0}, g_peak{0};
std::atomic<long long> g_live{0};
std::atomic<unsigned long long> g_bucket[64];

inline int bucket_of(size_t n) { return n <= 1 ? 0 : 64 - __builtin_clzll(static_cast<unsigned long long>(n - 1)); }

inline void on_alloc(void* p) {
  if (!p) return;
  const size_t n = malloc_usable_size(p);
  g_count.fetch_add(1, R);
  g_bytes.fetch_add(n, R);
  const long long live = g_live.fetch_add(static_cast<long long>(n), R) + static_cast<long long>(n);
  unsigned long long peak = g_peak.load(R);
  while (live > 0 && static_cast<unsigned long long>(live) > peak &&
         !g_peak.compare_exchange_weak(peak, static_cast<unsigned long long>(live), R)) {
  }
  const int b = bucket_of(n);
  g_bucket[b < 63 ? b : 63].fetch_add(1, R);
}

inline void on_free(size_t usable) {
  g_frees.fetch_add(1, R);
  g_live.fetch_sub(static_cast<long long>(usable), R);
}

void reset_in_child() {  // a forked child starts its own account
  g_count = 0;
  g_bytes = 0;
  g_frees = 0;
  g_peak = 0;
  g_live = 0;
  for (auto& b : g_bucket) b = 0;
}

__attribute__((constructor)) void init() { pthread_atfork(nullptr, nullptr, reset_in_child); }

__attribute__((destructor)) void report() {
  const char* dir = getenv("WZ_PROBE_DIR");
  if (!dir || !*dir) return;
  char path[4096];
  std::snprintf(path, sizeof path, "%s/alloc.%d", dir, static_cast<int>(getpid()));
  const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (fd < 0) return;
  char buf[4096];
  const long long live = g_live.load(R);
  int n = std::snprintf(buf, sizeof buf, "wz-alloc 1\npid %d\ncount %llu\nbytes %llu\nfrees %llu\nlive_peak %llu\nlive_end %lld\n",
                        static_cast<int>(getpid()), g_count.load(R), g_bytes.load(R), g_frees.load(R), g_peak.load(R),
                        live > 0 ? live : 0);
  for (int k = 0; k < 64 && n > 0 && n < static_cast<int>(sizeof buf) - 64; ++k)
    if (unsigned long long c = g_bucket[k].load(R)) n += std::snprintf(buf + n, sizeof buf - static_cast<size_t>(n), "bucket %d %llu\n", k, c);
  if (n > 0) {
    ssize_t w = write(fd, buf, static_cast<size_t>(n));
    (void)w;
  }
  close(fd);
}

}  // namespace

extern "C" {

void* malloc(size_t n) {
  void* p = __libc_malloc(n);
  on_alloc(p);
  return p;
}

void free(void* p) {
  if (p) on_free(malloc_usable_size(p));
  __libc_free(p);
}

void* calloc(size_t a, size_t b) {
  void* p = __libc_calloc(a, b);
  on_alloc(p);
  return p;
}

void* realloc(void* p, size_t n) {
  const size_t old = p ? malloc_usable_size(p) : 0;
  void* q = __libc_realloc(p, n);
  if (q) {
    if (p) on_free(old);
    on_alloc(q);
  } else if (p && n == 0) {
    on_free(old);
  }
  return q;
}

void* memalign(size_t align, size_t n) {
  void* p = __libc_memalign(align, n);
  on_alloc(p);
  return p;
}

void* aligned_alloc(size_t align, size_t n) { return memalign(align, n); }

int posix_memalign(void** out, size_t align, size_t n) {
  if (align < sizeof(void*) || (align & (align - 1)) != 0) return EINVAL;
  void* p = memalign(align, n);
  if (!p && n) return ENOMEM;
  *out = p;
  return 0;
}

void* valloc(size_t n) { return memalign(static_cast<size_t>(sysconf(_SC_PAGESIZE)), n); }

void* pvalloc(size_t n) {
  const auto page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
  return memalign(page, (n + page - 1) & ~(page - 1));
}

}  // extern "C"
