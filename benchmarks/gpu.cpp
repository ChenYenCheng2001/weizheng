// GPU workload through the CUDA driver API (dlopen libcuda) and hand-written PTX, so it
// builds without a CUDA toolkit. Exit 3 means "no usable CUDA driver" (tests skip on it).

#include <dlfcn.h>

#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

namespace {

constexpr const char* kPtx = R"(
.version 7.0
.target sm_52
.address_size 64
.visible .entry saxpy(.param .u64 px, .param .u64 py, .param .f32 pa, .param .u32 pn)
{
  .reg .pred %p<2>;
  .reg .f32 %f<5>;
  .reg .b32 %r<6>;
  .reg .b64 %rd<8>;
  ld.param.u64 %rd1, [px];
  ld.param.u64 %rd2, [py];
  ld.param.f32 %f1, [pa];
  ld.param.u32 %r2, [pn];
  mov.u32 %r3, %ctaid.x;
  mov.u32 %r4, %ntid.x;
  mov.u32 %r5, %tid.x;
  mad.lo.s32 %r1, %r3, %r4, %r5;
  setp.ge.u32 %p1, %r1, %r2;
  @%p1 bra DONE;
  cvta.to.global.u64 %rd3, %rd1;
  cvta.to.global.u64 %rd4, %rd2;
  mul.wide.u32 %rd5, %r1, 4;
  add.s64 %rd6, %rd3, %rd5;
  ld.global.f32 %f2, [%rd6];
  add.s64 %rd7, %rd4, %rd5;
  ld.global.f32 %f3, [%rd7];
  fma.rn.f32 %f4, %f1, %f2, %f3;
  st.global.f32 [%rd7], %f4;
DONE:
  ret;
}
)";

using CUresult = int;
using CUdeviceptr = unsigned long long;

template <class F>
F sym(void* h, const char* n) {
  return reinterpret_cast<F>(dlsym(h, n));
}

}  // namespace

int gpu_main(long mb, long iters, long hold_ms) {
  void* h = dlopen("libcuda.so.1", RTLD_NOW);
  if (!h) {
    std::fprintf(stderr, "no CUDA driver: %s\n", dlerror());
    return 3;
  }
  auto cuInit = sym<CUresult (*)(unsigned)>(h, "cuInit");
  auto cuDeviceGet = sym<CUresult (*)(int*, int)>(h, "cuDeviceGet");
  auto cuCtxCreate = sym<CUresult (*)(void**, unsigned, int)>(h, "cuCtxCreate_v2");
  auto cuMemAlloc = sym<CUresult (*)(CUdeviceptr*, size_t)>(h, "cuMemAlloc_v2");
  auto cuMemFree = sym<CUresult (*)(CUdeviceptr)>(h, "cuMemFree_v2");
  auto cuMemcpyHtoD = sym<CUresult (*)(CUdeviceptr, const void*, size_t)>(h, "cuMemcpyHtoD_v2");
  auto cuMemcpyDtoH = sym<CUresult (*)(void*, CUdeviceptr, size_t)>(h, "cuMemcpyDtoH_v2");
  auto cuModuleLoadData = sym<CUresult (*)(void**, const void*)>(h, "cuModuleLoadData");
  auto cuModuleGetFunction = sym<CUresult (*)(void**, void*, const char*)>(h, "cuModuleGetFunction");
  auto cuLaunchKernel = sym<CUresult (*)(void*, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned,
                                         void*, void**, void**)>(h, "cuLaunchKernel");
  auto cuCtxSynchronize = sym<CUresult (*)()>(h, "cuCtxSynchronize");
  auto cuCtxDestroy = sym<CUresult (*)(void*)>(h, "cuCtxDestroy_v2");
  if (!cuInit || !cuLaunchKernel || !cuCtxCreate) return 3;
  int dev = 0;
  void *ctx = nullptr, *mod = nullptr, *fn = nullptr;
  if (cuInit(0) || cuDeviceGet(&dev, 0)) {
    std::fprintf(stderr, "no CUDA device\n");
    return 3;
  }
  if (cuCtxCreate(&ctx, 0, dev) || cuModuleLoadData(&mod, kPtx) || cuModuleGetFunction(&fn, mod, "saxpy")) {
    std::fprintf(stderr, "CUDA setup failed\n");
    return 1;
  }
  const size_t bytes = static_cast<size_t>(mb) << 20, n = bytes / sizeof(float);
  std::vector<float> host(n, 1.0f);
  CUdeviceptr x = 0, y = 0;
  if (cuMemAlloc(&x, bytes) || cuMemAlloc(&y, bytes)) return 1;
  cuMemcpyHtoD(x, host.data(), bytes);
  cuMemcpyHtoD(y, host.data(), bytes);
  float a = 2.0f;
  unsigned count = static_cast<unsigned>(n);
  void* params[] = {&x, &y, &a, &count};
  const unsigned block = 256, grid = static_cast<unsigned>((n + block - 1) / block);
  for (long i = 0; i < iters; ++i)
    if (cuLaunchKernel(fn, grid, 1, 1, block, 1, 1, 0, nullptr, params, nullptr)) return 1;
  cuCtxSynchronize();
  std::this_thread::sleep_for(std::chrono::milliseconds(hold_ms));
  cuMemcpyDtoH(host.data(), y, sizeof(float) * 16);
  std::printf("y[0]=%g launches=%ld bytes=%zu\n", host[0], iters, 2 * bytes);
  cuMemFree(x);
  cuMemFree(y);
  cuCtxDestroy(ctx);
  return 0;
}
