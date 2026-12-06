// Totals per region, tier and first word of the note; counts the distinct customers of each group.
#include <algorithm>

#include "common.hpp"

namespace {

std::string key_of(const Joined& j) {
  const std::string first = j.order.note.substr(0, j.order.note.find(' '));
  return j.order.region + "/" + (j.tier.empty() ? "unknown" : j.tier) + "/" + first;
}

Group& group_of(std::vector<Group>& groups, const std::string& key) {
  for (auto& g : groups)
    if (g.key == key) return g;
  groups.push_back(Group{key, 0, 0, {}});
  return groups.back();
}

}  // namespace

std::vector<Group> aggregate(const std::vector<Joined>& rows) {
  std::vector<Group> groups;
  for (const auto& r : rows) {
    Group& g = group_of(groups, key_of(r));
    g.cents += r.order.cents;
    ++g.orders;
    if (std::find(g.customers.begin(), g.customers.end(), r.order.customer) == g.customers.end()) g.customers.push_back(r.order.customer);
  }
  return groups;
}
