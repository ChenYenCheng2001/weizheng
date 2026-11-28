// wz-bench: workloads with known ground truth, used by validation/ and the agent experiments.
//   wz-bench cpu threads=2 ms=500        busy threads
//   wz-bench mem mb=256 hold_ms=300       touch N MiB and hold
//   wz-bench io mb=64 dir=.               write+fsync N MiB, then delete
//   wz-bench alloc n=100000 size=64 leak=0
//   wz-bench spawn children=4 ms=200      parallel child processes burning CPU
//   wz-bench hot ms=500                   hot_a ~75% / hot_b ~25% of CPU
//   wz-bench matmul n=512 variant=naive|transposed|blocked
//   wz-bench gpu mb=256 iters=200 hold_ms=300   (CUDA driver API + PTX, no toolkit needed)

#include <fcntl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <vector>

int gpu_main(long mb, long iters, long hold_ms);  // gpu.cpp

namespace {

using Clock = std::chrono::steady_clock;
std::map<std::string, std::string> g_args;

long arg(const char* k, long def) {
  auto it = g_args.find(k);
  return it == g_args.end() ? def : std::atol(it->second.c_str());
}
std::string sarg(const char* k, const char* def) {
  auto it = g_args.find(k);
  return it == g_args.end() ? def : it->second;
}

volatile double g_sink;

// CPU and spawn default to wall time. Fidelity tests can request scheduled CPU time.
std::chrono::nanoseconds thread_cpu_time() {
  timespec ts{};
  if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) != 0) {
    std::perror("clock_gettime(CLOCK_THREAD_CPUTIME_ID)");
    std::abort();
  }
  return std::chrono::seconds(ts.tv_sec) + std::chrono::nanoseconds(ts.tv_nsec);
}

template <typename Now>
void spin_until_elapsed(long ms, Now now) {
  const auto end = now() + std::chrono::milliseconds(ms);
  double x = 1.0;
  while (now() < end)
    for (int i = 0; i < 10000; ++i) x = x * 1.0000001 + 1e-9;
  thread_local volatile double sink;
  sink = x;
}

void spin_for(long ms, bool cpu_clock) {
  if (cpu_clock) spin_until_elapsed(ms, thread_cpu_time);
  else spin_until_elapsed(ms, Clock::now);
}

int cpu() {
  std::vector<std::thread> t;
  const bool cpu_clock = sarg("clock", "wall") == "cpu";
  for (long i = 0; i < arg("threads", 1); ++i) t.emplace_back(spin_for, arg("ms", 500), cpu_clock);
  for (auto& x : t) x.join();
  return 0;
}

int mem() {
  const size_t n = static_cast<size_t>(arg("mb", 256)) << 20;
  auto* p = static_cast<char*>(std::malloc(n));
  if (!p) return 1;
  for (size_t i = 0; i < n; i += 4096) p[i] = static_cast<char>(i);
  std::this_thread::sleep_for(std::chrono::milliseconds(arg("hold_ms", 300)));
  g_sink = p[n / 2];
  std::free(p);
  return 0;
}

int io() {
  const std::string path = sarg("dir", ".") + "/wz-bench-io." + std::to_string(getpid());
  const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0) return 1;
  std::vector<char> buf(1 << 20, 'x');
  for (long i = 0; i < arg("mb", 64); ++i)
    if (write(fd, buf.data(), buf.size()) != static_cast<ssize_t>(buf.size())) return 1;
  fsync(fd);
  close(fd);
  unlink(path.c_str());
  return 0;
}

int alloc() {
  const long n = arg("n", 100000), size = arg("size", 64), leak = arg("leak", 0);
  for (long i = 0; i < n; ++i) {
    auto* p = static_cast<char*>(std::malloc(static_cast<size_t>(size)));
    asm volatile("" : : "g"(p) : "memory");  // the pointer escapes: the compiler may not elide malloc/free
    p[0] = static_cast<char>(i);
    std::free(p);
  }
  for (long i = 0; i < leak; ++i) {
    auto* p = static_cast<char*>(std::malloc(static_cast<size_t>(size)));
    asm volatile("" : : "g"(p) : "memory");
  }
  return 0;
}

int spawn() {
  std::vector<pid_t> kids;
  const bool cpu_clock = sarg("clock", "wall") == "cpu";
  for (long i = 0; i < arg("children", 4); ++i) {
    const pid_t p = fork();
    if (p == 0) {
      spin_for(arg("ms", 200), cpu_clock);
      _exit(0);
    }
    kids.push_back(p);
  }
  for (pid_t p : kids) waitpid(p, nullptr, 0);
  return 0;
}

__attribute__((noinline)) double hot_a(double x) {
  for (int i = 0; i < 3'000'000; ++i) x = x * 1.0000001 + 1e-9;
  return x;
}
__attribute__((noinline)) double hot_b(double x) {
  for (int i = 0; i < 1'000'000; ++i) x = x * 1.0000001 + 1e-9;
  return x;
}

int hot() {
  const auto end = Clock::now() + std::chrono::milliseconds(arg("ms", 500));
  double x = 1;
  while (Clock::now() < end) x = hot_b(hot_a(x));
  g_sink = x;
  return 0;
}

__attribute__((noinline)) void mm_naive(const float* a, const float* b, float* c, long n) {
  for (long i = 0; i < n; ++i)
    for (long j = 0; j < n; ++j) {
      float s = 0;
      for (long k = 0; k < n; ++k) s += a[i * n + k] * b[k * n + j];
      c[i * n + j] = s;
    }
}

__attribute__((noinline)) void mm_transposed(const float* a, const float* b, float* c, long n) {
  std::vector<float> bt(static_cast<size_t>(n * n));  // extra n^2 floats: faster, more memory
  for (long i = 0; i < n; ++i)
    for (long j = 0; j < n; ++j) bt[static_cast<size_t>(j * n + i)] = b[i * n + j];
  for (long i = 0; i < n; ++i)
    for (long j = 0; j < n; ++j) {
      float s = 0;
      for (long k = 0; k < n; ++k) s += a[i * n + k] * bt[static_cast<size_t>(j * n + k)];
      c[i * n + j] = s;
    }
}

__attribute__((noinline)) void mm_blocked(const float* a, const float* b, float* c, long n) {
  constexpr long B = 64;
  std::memset(c, 0, sizeof(float) * static_cast<size_t>(n * n));
  for (long ii = 0; ii < n; ii += B)
    for (long kk = 0; kk < n; kk += B)
      for (long i = ii; i < std::min(ii + B, n); ++i)
        for (long k = kk; k < std::min(kk + B, n); ++k) {
          const float aik = a[i * n + k];
          for (long j = 0; j < n; ++j) c[i * n + j] += aik * b[k * n + j];
        }
}

int matmul() {
  const long n = arg("n", 512);
  const std::string v = sarg("variant", "naive");
  std::vector<float> a(static_cast<size_t>(n * n)), b(a.size()), c(a.size());
  for (size_t i = 0; i < a.size(); ++i) {
    a[i] = static_cast<float>(i % 7) * 0.5f;
    b[i] = static_cast<float>(i % 5) * 0.25f;
  }
  if (v == "naive") mm_naive(a.data(), b.data(), c.data(), n);
  else if (v == "transposed") mm_transposed(a.data(), b.data(), c.data(), n);
  else if (v == "blocked") mm_blocked(a.data(), b.data(), c.data(), n);
  else return 2;
  double sum = 0;
  for (float x : c) sum += x;
  std::printf("checksum %.6e\n", sum);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fputs("usage: wz-bench cpu|mem|io|alloc|spawn|hot|matmul|gpu [key=value...]\n", stderr);
    return 2;
  }
  for (int i = 2; i < argc; ++i) {
    const char* eq = std::strchr(argv[i], '=');
    if (eq) g_args[std::string(argv[i], static_cast<size_t>(eq - argv[i]))] = eq + 1;
  }
  const std::string w = argv[1];
  if (w == "cpu") return cpu();
  if (w == "mem") return mem();
  if (w == "io") return io();
  if (w == "alloc") return alloc();
  if (w == "spawn") return spawn();
  if (w == "hot") return hot();
  if (w == "matmul") return matmul();
  if (w == "gpu") return gpu_main(arg("mb", 256), arg("iters", 200), arg("hold_ms", 300));
  std::fprintf(stderr, "unknown workload %s\n", w.c_str());
  return 2;
}
