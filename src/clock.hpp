#pragma once

#include <cstdint>

namespace wz {

int64_t mono_ns();
int64_t real_ns();

// REALTIME = MONOTONIC + offset_ns, with |error| <= error_ns.
struct ClockCalibration {
  int64_t mono_ns = 0;
  int64_t real_ns = 0;
  int64_t offset_ns = 0;
  int64_t error_ns = 0;
};

// Tightest of several REALTIME/MONOTONIC/REALTIME brackets.
ClockCalibration calibrate_clock();

}  // namespace wz
