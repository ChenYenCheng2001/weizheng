#pragma once
// Are two JSON documents the same, numbers within a tolerance? As Python's math.isclose: |a-b| <= max(rtol*max(|a|,|b|), atol).

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace wz {

struct JsonComparison {
  struct Difference {
    std::string path;
    nlohmann::json a, b;  // null when the value exists on one side only (see `only_in`)
    std::string only_in;
  };
  std::size_t values = 0, different = 0;
  double largest = 0;  // the largest |a-b| of two numbers, also when it is within the tolerance
  std::string largest_at;
  std::vector<Difference> examples;  // at most 3
};

// Text nested deeper than this is not compared: recursion must not exhaust the stack.
inline constexpr int kMaxJsonDepth = 64;
inline int json_depth(std::string_view text) {
  int depth = 0, deepest = 0;
  bool in_string = false, escaped = false;
  for (const char c : text) {
    if (escaped) escaped = false;
    else if (in_string) {
      if (c == '\\') escaped = true;
      else if (c == '"') in_string = false;
    } else if (c == '"') in_string = true;
    else if (c == '[' || c == '{') deepest = std::max(deepest, ++depth);
    else if (c == ']' || c == '}') --depth;
  }
  return deepest;
}

inline void compare_json(const nlohmann::json& a, const nlohmann::json& b, double rtol, double atol, JsonComparison& out,
                         const std::string& path = "") {
  auto differs = [&](std::string at, const nlohmann::json* x, const nlohmann::json* y) {
    ++out.different;
    if (out.examples.size() >= 3) return;
    out.examples.push_back({at.empty() ? "/" : at, x ? *x : nlohmann::json(), y ? *y : nlohmann::json(), !x ? "b" : !y ? "a" : ""});
  };
  if (a.is_object() && b.is_object()) {
    std::set<std::string> keys;
    for (const auto& [k, v] : a.items()) keys.insert(k);
    for (const auto& [k, v] : b.items()) keys.insert(k);
    for (const auto& k : keys) {
      const std::string at = path + "/" + k;
      if (!a.contains(k) || !b.contains(k)) {
        ++out.values;
        differs(at, a.contains(k) ? &a[k] : nullptr, b.contains(k) ? &b[k] : nullptr);
      } else compare_json(a[k], b[k], rtol, atol, out, at);
    }
  } else if (a.is_array() && b.is_array()) {
    for (std::size_t i = 0; i < std::max(a.size(), b.size()); ++i) {
      const std::string at = path + "/" + std::to_string(i);
      if (i >= a.size() || i >= b.size()) {
        ++out.values;
        differs(at, i < a.size() ? &a[i] : nullptr, i < b.size() ? &b[i] : nullptr);
      } else compare_json(a[i], b[i], rtol, atol, out, at);
    }
  } else if (a.is_number() && b.is_number()) {
    ++out.values;
    if (a.is_number_integer() && b.is_number_integer() && a == b) return;  // beyond 2^53 a double cannot tell
    const double x = a.get<double>(), y = b.get<double>(), gap = std::fabs(x - y);
    if (gap > out.largest) {
      out.largest = gap;
      out.largest_at = path.empty() ? "/" : path;
    }
    const bool exact = a.is_number_integer() && b.is_number_integer() && rtol == 0 && atol == 0;
    if (exact || !(gap <= std::max(rtol * std::max(std::fabs(x), std::fabs(y)), atol))) differs(path, &a, &b);
  } else {
    ++out.values;
    if (a != b) differs(path, &a, &b);
  }
}

}  // namespace wz
