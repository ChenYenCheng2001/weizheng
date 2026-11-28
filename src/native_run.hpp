#pragma once

#include <filesystem>

#include "ops.hpp"

namespace wz {

struct NativeExit {
  std::string status = "ok";
  int exit_code = 0;
  std::optional<int> signal;
  std::optional<double> user_s, system_s, peak_rss_bytes;
  int64_t started_ns = 0, wall_ns = 0;
  std::string error;
};

NativeExit run_native(const CollectArgs& args, double timeout_s, const std::filesystem::path& stdout_path,
                      const std::filesystem::path& stderr_path);

}  // namespace wz
