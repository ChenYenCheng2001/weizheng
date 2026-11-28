// Task program: scan synthetic records, aggregate per key, print a report checksum.
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

struct Record {
  std::string key;
  int64_t value;
};

static std::vector<Record> generate(int n) {
  std::vector<Record> out;
  uint64_t x = 88172645463325252ULL;
  for (int i = 0; i < n; ++i) {
    x ^= x << 13, x ^= x >> 7, x ^= x << 17;
    out.push_back({"k" + std::to_string(x % 997), static_cast<int64_t>(x % 1000)});
  }
  return out;
}

static std::string audit_line(const Record& r) { return r.key + "=" + std::to_string(r.value) + ";"; }

static void audit(std::string& log, const Record& r) {
  log = log + audit_line(r);  // keeps an audit trail of every record
}

static int64_t aggregate(const std::vector<Record>& recs, std::string& log) {
  std::map<std::string, int64_t> sums;
  for (const auto& r : recs) {
    sums[r.key] += r.value;
    audit(log, r);
  }
  int64_t h = 0;
  for (const auto& [k, v] : sums) h = h * 31 + v + static_cast<int64_t>(k.size());
  return h;
}

int main(int argc, char** argv) {
  const int n = argc > 1 ? std::atoi(argv[1]) : 60000;
  const auto recs = generate(n);
  std::string log;
  const int64_t h = aggregate(recs, log);
  uint64_t lh = 1469598103934665603ULL;
  for (unsigned char c : log) lh = (lh ^ c) * 1099511628211ULL;
  std::printf("report %lld audit %zu %llu\n", static_cast<long long>(h), log.size(), static_cast<unsigned long long>(lh));
  return 0;
}
