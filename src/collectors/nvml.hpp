#pragma once
// NVML loaded at runtime (dlopen): no build dependency, and absence is an explicit unknown.

#include <string>
#include <vector>

namespace wz {

struct NvmlMemory {
  unsigned long long total, free, used;
};
struct NvmlUtil {
  unsigned int gpu, memory;
};
struct NvmlProc {  // nvmlProcessInfo_t (v2/v3)
  unsigned int pid;
  unsigned long long used;
  unsigned int gpu_instance, compute_instance;
};

struct Nvml {
  using Dev = void*;
  bool ok = false;
  std::string error;  // why NVML is unavailable
  std::vector<Dev> devs;
  std::string driver;

  int (*name)(Dev, char*, unsigned) = nullptr;
  int (*uuid)(Dev, char*, unsigned) = nullptr;
  int (*memory)(Dev, NvmlMemory*) = nullptr;
  int (*util)(Dev, NvmlUtil*) = nullptr;
  int (*power)(Dev, unsigned*) = nullptr;        // mW
  int (*power_limit)(Dev, unsigned*) = nullptr;  // mW
  int (*temperature)(Dev, int, unsigned*) = nullptr;
  int (*clock)(Dev, int, unsigned*) = nullptr;   // MHz
  int (*energy)(Dev, unsigned long long*) = nullptr;  // mJ since driver load
  int (*throttle)(Dev, unsigned long long*) = nullptr;
  int (*procs)(Dev, unsigned*, NvmlProc*) = nullptr;
  const char* (*err_str)(int) = nullptr;

  static Nvml& get();  // initialised once per process
  std::string err(int rc) const;
};

constexpr int kNvmlSuccess = 0;
constexpr int kNvmlNotSupported = 3;
constexpr int kNvmlNoPermission = 4;
constexpr int kNvmlInsufficientSize = 7;

}  // namespace wz
