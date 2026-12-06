// Deterministic synthetic input: the same for every run with the same n.
#include "common.hpp"

namespace {

struct Rng {
  uint64_t x;
  uint64_t next() {
    x ^= x << 13, x ^= x >> 7, x ^= x << 17;
    return x;
  }
  int below(int n) { return static_cast<int>(next() % static_cast<uint64_t>(n)); }
};

const char* kRegions[] = {"north", "south", "east", "west", "central"};
const char* kTiers[] = {"basic", "plus", "pro"};
const char* kWords[] = {"urgent", "gift", "standard", "return", "bulk", "sample", "renewal", "trial"};

std::string code_of(int i) {
  std::string s = std::to_string(i);
  return "C" + std::string(6 - s.size(), '0') + s;
}

}  // namespace

std::vector<Customer> make_customers(int n) {
  const int m = n / 8 + 1;
  std::vector<Customer> out;
  Rng r{2463534242ULL};
  for (int i = 0; i < m; ++i) {
    Customer c{code_of(i * 3 + 1), "customer " + std::to_string(r.below(100000)), kTiers[r.below(3)]};
    out.push_back(c);
  }
  for (int i = m - 1; i > 0; --i) std::swap(out[i], out[r.below(i + 1)]);
  return out;
}

std::vector<std::string> make_lines(int n) {
  const int m = n / 8 + 1;
  std::vector<std::string> out;
  Rng r{88172645463325252ULL};
  for (int i = 0; i < n; ++i) {
    const int c = r.below(40) == 0 ? 999999 - r.below(50) : r.below(m) * 3 + 1;  // some have no customer
    std::string note = kWords[r.below(8)];
    for (int w = r.below(4); w > 0; --w) note += std::string(" ") + kWords[r.below(8)];
    out.push_back("O" + std::to_string(i) + ";" + code_of(c) + ";" + kRegions[r.below(5)] + ";" + std::to_string(r.below(50000) + 1) + ";" + note);
  }
  return out;
}
