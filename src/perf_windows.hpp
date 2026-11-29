#pragma once
// Windows performance counters, read through the PerfLib V2 consumer API. PDH gives the same numbers but loads every
// legacy counter library first (643 ms here, against 0.2 ms), which would delay each measurement.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wz {

class PerfCounter {
 public:
  PerfCounter(const GUID& counter_set, ULONG counter);  // every instance of one counter
  ~PerfCounter();
  PerfCounter(const PerfCounter&) = delete;
  PerfCounter& operator=(const PerfCounter&) = delete;
  // (instance, raw value); null when the counter set does not exist or cannot be read.
  std::optional<std::vector<std::pair<std::wstring, long long>>> read();

 private:
  HANDLE query_ = nullptr;
  std::vector<BYTE> buffer_;
};

// In-box counter sets; their ids are part of their manifests.
inline constexpr GUID kGpuProcessMemory = {0xF802502B, 0x77B4, 0x4713, {0x81, 0xB3, 0x3B, 0xE0, 0x57, 0x59, 0xDA, 0x5D}};
inline constexpr ULONG kGpuDedicatedUsage = 4, kGpuSharedUsage = 5;
inline constexpr GUID kGpuEngine = {0x978C167D, 0x4764, 0x4D9C, {0x98, 0x24, 0x14, 0x74, 0x73, 0x51, 0xDC, 0x81}};
inline constexpr ULONG kGpuRunningTime = 1;  // 100 ns
inline constexpr GUID kEnergyMeter = {0x06EBF20D, 0x17FB, 0x4338, {0xA0, 0x8D, 0x7A, 0x99, 0xF1, 0x7C, 0xA6, 0x78}};
inline constexpr ULONG kEnergyMeterEnergy = 2;  // picowatt-hours

// Sum of the RAPL package meters in joules; null when the machine reports none.
std::optional<double> package_energy_joules();

}  // namespace wz
