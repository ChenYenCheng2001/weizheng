#pragma once

#include <filesystem>
#include <functional>

#include "ops.hpp"
#include "types.hpp"

namespace wz {

// What to observe while the target runs, beyond its own process accounting. Null for a setup step.
struct NativeObserve {
  int64_t interval_ns = 100'000'000;
  std::size_t max_nodes = 100;                          // per node kind
  std::function<bool(std::string_view)> collector_on;  // enabled by --only
  std::vector<std::string> env;                       // NAME=VALUE set for the target (probes)
};

struct NativeExit {
  std::string status = "ok";
  int exit_code = 0;
  std::optional<int> signal;
  std::optional<double> user_s, system_s, peak_rss_bytes;
  int64_t started_ns = 0, wall_ns = 0;
  std::string error;
  std::vector<std::string> notes;
  Output out;  // further observations (Windows)
};

NativeExit run_native(const CollectArgs& args, double timeout_s, const std::filesystem::path& stdout_path,
                      const std::filesystem::path& stderr_path, const NativeObserve* observe = nullptr);

}  // namespace wz
