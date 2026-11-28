#include "clock.hpp"

#ifdef _WIN32
#include <chrono>
#else
#include <time.h>
#endif

namespace wz {
#ifdef _WIN32
int64_t mono_ns() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
}
int64_t real_ns() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::system_clock::now().time_since_epoch()).count();
}
#else
namespace {
int64_t now(clockid_t id) {
  timespec ts{};
  clock_gettime(id, &ts);
  return static_cast<int64_t>(ts.tv_sec) * 1'000'000'000 + ts.tv_nsec;
}
}  // namespace

int64_t mono_ns() { return now(CLOCK_MONOTONIC); }
int64_t real_ns() { return now(CLOCK_REALTIME); }
#endif

ClockCalibration calibrate_clock() {
  ClockCalibration best{};
  int64_t best_window = INT64_MAX;
  for (int i = 0; i < 16; ++i) {
    const int64_t r1 = real_ns();
    const int64_t m = mono_ns();
    const int64_t r2 = real_ns();
    if (r2 - r1 < best_window) {
      best_window = r2 - r1;
      best.mono_ns = m;
      best.real_ns = r1 + (r2 - r1) / 2;
      best.offset_ns = best.real_ns - m;
      best.error_ns = (r2 - r1) / 2 + 1;
    }
  }
  return best;
}

}  // namespace wz
