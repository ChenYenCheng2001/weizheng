// Ranking and printing.
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <sstream>

#include "common.hpp"

// Largest amount first; ties in the order in which the groups first appeared.
void rank(std::vector<Group>& groups) {
  for (size_t i = 1; i < groups.size(); ++i)
    for (size_t j = i; j > 0 && groups[j - 1].cents < groups[j].cents; --j) std::swap(groups[j - 1], groups[j]);
}

void print_report(const std::vector<Group>& groups, int64_t unmatched) {
  int64_t total = 0, running = 0;
  for (const auto& g : groups) total += g.cents;
  for (const auto& g : groups) {
    running += g.cents;
    std::ostringstream line;
    char share[32];
    std::snprintf(share, sizeof share, "%.4f", total ? static_cast<double>(running) / static_cast<double>(total) : 0.0);
    line << g.key << " orders " << g.orders << " customers " << g.customers.size() << " cents " << g.cents << " cumulative " << share;
    std::cout << line.str() << std::endl;
  }
  std::cout << "unmatched " << unmatched << " total " << total << std::endl;
}
