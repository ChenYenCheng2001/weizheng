// Task program: ./report [orders]
#include <cstdlib>

#include "common.hpp"

int main(int argc, char** argv) {
  const int n = argc > 1 ? std::atoi(argv[1]) : 60000;
  const auto customers = make_customers(n);
  const auto orders = parse(make_lines(n));
  const auto rows = join(orders, customers);
  int64_t unmatched = 0;
  for (const auto& r : rows)
    if (r.tier.empty()) ++unmatched;
  auto groups = aggregate(rows);
  rank(groups);
  print_report(groups, unmatched);
}
