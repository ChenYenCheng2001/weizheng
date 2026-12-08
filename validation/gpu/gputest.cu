// GPU workloads with a known answer, for validation/gpu/run.sh.
//   gputest spin <us> <n>                 n kernels, each spinning <us> µs on %globaltimer
//   gputest copy <MiB> <n> <pinned|pageable>  n HtoD then n DtoH copies of <MiB>
//   gputest tiny <n>                      n empty kernels
//   gputest syncy <n>                     n tiny kernels, cudaDeviceSynchronize after each
//   gputest hold <seconds>                spin kernels back to back for <seconds> (other load)
#include <cuda_runtime.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <vector>

#define CK(x) do { cudaError_t e = (x); if (e != cudaSuccess) { fprintf(stderr, "%s: %s\n", #x, cudaGetErrorString(e)); exit(2); } } while (0)

__device__ unsigned long long gtimer() {
  unsigned long long t;
  asm volatile("mov.u64 %0, %%globaltimer;" : "=l"(t));
  return t;
}
__global__ void spin(unsigned long long ns) {
  const unsigned long long t0 = gtimer();
  while (gtimer() - t0 < ns) {}
}
__global__ void tiny() {}

static long long raw_ns() {
  timespec t;
  clock_gettime(CLOCK_MONOTONIC_RAW, &t);
  return t.tv_sec * 1000000000LL + t.tv_nsec;
}
static long long g_main0;
static void write_timing() {  // the program's own time, main to exit, appended to $GPU_TIMING
  if (const char* p = getenv("GPU_TIMING"))
    if (FILE* f = fopen(p, "a")) { fprintf(f, "%lld\n", raw_ns() - g_main0); fclose(f); }
}

int main(int argc, char** argv) {
  g_main0 = raw_ns();
  atexit(write_timing);
  if (argc < 3) { fprintf(stderr, "usage: see source\n"); return 2; }
  CK(cudaFree(0));
  const char* mode = argv[1];
  if (!strcmp(mode, "spin")) {
    const unsigned long long us = strtoull(argv[2], 0, 10);
    const int n = atoi(argv[3]);
    // Host clock as a third reference: launches queue, so host time ≈ GPU busy time + first-launch latency.
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < n; ++i) spin<<<1, 1>>>(us * 1000ULL);
    CK(cudaDeviceSynchronize());
    const double host_ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count();
    printf("spin us=%llu n=%d host_ns=%.0f\n", us, n, host_ns);
  } else if (!strcmp(mode, "copy")) {
    const size_t bytes = size_t(atoi(argv[2])) << 20;
    const int n = atoi(argv[3]);
    const bool pinned = argc > 4 && !strcmp(argv[4], "pinned");
    void* h;
    if (pinned) CK(cudaMallocHost(&h, bytes)); else { h = malloc(bytes); memset(h, 1, bytes); }
    void* d;
    CK(cudaMalloc(&d, bytes));
    for (int i = 0; i < n; ++i) CK(cudaMemcpy(d, h, bytes, cudaMemcpyHostToDevice));
    for (int i = 0; i < n; ++i) CK(cudaMemcpy(h, d, bytes, cudaMemcpyDeviceToHost));
    CK(cudaDeviceSynchronize());
    printf("copy bytes=%zu n=%d %s htod=%zu dtoh=%zu\n", bytes, n, pinned ? "pinned" : "pageable", bytes * n, bytes * n);
  } else if (!strcmp(mode, "tiny") || !strcmp(mode, "syncy")) {
    const int n = atoi(argv[2]);
    const bool sync = !strcmp(mode, "syncy");
    for (int i = 0; i < n; ++i) { tiny<<<1, 32>>>(); if (sync) CK(cudaDeviceSynchronize()); }
    CK(cudaDeviceSynchronize());
    printf("%s n=%d\n", mode, n);
  } else if (!strcmp(mode, "hold")) {
    const double s = atof(argv[2]);
    const int n = int(s * 1000);  // 1 ms kernels filling every SM
    int sms = 0;
    CK(cudaDeviceGetAttribute(&sms, cudaDevAttrMultiProcessorCount, 0));
    for (int i = 0; i < n; ++i) spin<<<sms * 8, 256>>>(1000000ULL);
    CK(cudaDeviceSynchronize());
    printf("hold s=%g\n", s);
  } else {
    fprintf(stderr, "unknown mode\n");
    return 2;
  }
  return 0;
}
