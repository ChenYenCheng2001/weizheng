#pragma once
// Is a difference more than noise? As asv (airspeed velocity) decides it: the Mann-Whitney U test at p < 0.002 and a factor
// of 1.1 between the medians (asv/_stats.py, asv/commands/compare.py). One difference: with too few values for the test asv
// compares confidence intervals, wz says that there are too few.

#include <algorithm>
#include <cmath>
#include <numeric>
#include <string_view>
#include <vector>

namespace wz {

// What a verdict is about. Everything else is listed and does not decide: twenty tests find something by chance.
inline constexpr std::string_view kDeciding[] = {"time.wall", "time.cpu", "memory.rss.peak"};

inline double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  const std::size_t k = v.size() / 2;
  return v.size() % 2 ? v[k] : (v[k - 1] + v[k]) / 2;
}

// Two-sided p for complete separation: the smallest the exact test can give for these sizes.
inline double smallest_p(std::size_t n, std::size_t m) {
  double combinations = 1;
  for (std::size_t i = 1; i <= n; ++i) combinations *= static_cast<double>(m + i) / static_cast<double>(i);
  return std::min(1.0, 2 / combinations);
}

// Two-sided Mann-Whitney U as asv computes it: exact up to 20 values each, ties broken the least significant way.
inline double mann_whitney(const std::vector<double>& x, const std::vector<double>& y) {
  const long m = static_cast<long>(x.size()), n = static_cast<long>(y.size()), all = m * n, half = all / 2;
  if (all == 0) return 1;
  long u = 0, ties = 0;
  for (double a : x)
    for (double b : y) {
      u += a > b;
      ties += a == b;
    }
  if (u <= half && u + ties >= half) ties = half - u;
  const long low = std::min(u, all - u), high = std::min(u + ties, all - (u + ties)), ux = std::max(low, high);
  if (std::max(m, n) > 20) {
    const double z = (static_cast<double>(ux) - static_cast<double>(all) / 2) /
                     std::sqrt(static_cast<double>(all) * static_cast<double>(m + n + 1) / 12);
    return std::erfc(-z / std::sqrt(2.0));
  }
  // Arrangements with a given U: counts(m, n, u) = counts(m-1, n, u-n) + counts(m, n-1, u)
  std::vector<std::vector<double>> row(static_cast<std::size_t>(n) + 1, std::vector<double>(static_cast<std::size_t>(all) + 1, 0));
  for (auto& r : row) r[0] = 1;
  for (long i = 1; i <= m; ++i) {
    std::vector<std::vector<double>> next(static_cast<std::size_t>(n) + 1, std::vector<double>(static_cast<std::size_t>(all) + 1, 0));
    next[0][0] = 1;
    for (long j = 1; j <= n; ++j)
      for (long k = 0; k <= i * j; ++k)
        next[static_cast<std::size_t>(j)][static_cast<std::size_t>(k)] =
            next[static_cast<std::size_t>(j - 1)][static_cast<std::size_t>(k)] +
            (k >= j ? row[static_cast<std::size_t>(j)][static_cast<std::size_t>(k - j)] : 0);
    row = std::move(next);
  }
  const auto& counts = row[static_cast<std::size_t>(n)];
  const double total = std::accumulate(counts.begin(), counts.end(), 0.0);
  auto cdf = [&](long k) {
    double s = 0;
    for (long i = 0; i <= k && i <= all; ++i) s += counts[static_cast<std::size_t>(i)];
    return s / total;
  };
  return std::min(1.0, cdf(ux) + 1 - cdf(std::max(half, all - ux - 1)));
}

struct Evidence {
  double a = 0, b = 0, p = 1;  // medians and p
  bool possible = false;       // enough repetitions for any difference to reach alpha
  bool clear = false;          // p < alpha and the medians differ by the factor
  double relative() const { return a != 0 ? (b - a) / std::fabs(a) : (b == 0 ? 0 : 1); }
};

inline constexpr double kAlpha = 0.002, kFactor = 1.1;

inline Evidence compare(const std::vector<double>& a, const std::vector<double>& b, double threshold) {
  Evidence e;
  e.a = median(a);
  e.b = median(b);
  e.p = mann_whitney(a, b);
  e.possible = smallest_p(a.size(), b.size()) < kAlpha;
  const double factor = 1 + std::max(threshold, kFactor - 1);
  e.clear = e.p < kAlpha && (e.b > e.a * factor || e.b < e.a / factor);
  return e;
}

// --repeat auto: 10 repetitions, or 4 and more once they exceed 3 s and p < 0.002 is possible against the run to compare with
// (`other` values, 0 = none): 4 against 10 is the least. Never longer than 30 s, so slow commands can end with too few to tell.
inline bool enough(std::size_t n, double seconds, std::size_t other = 0) {
  return n >= 10 || seconds >= 30 || (n >= 4 && seconds >= 3 && (other == 0 || smallest_p(other, n) < kAlpha));
}

}  // namespace wz
