// Adds the name and tier of the customer to every order. Orders without a customer are kept, with empty fields.
#include "common.hpp"

namespace {

const Customer* find_customer(const std::vector<Customer>& customers, const std::string& code) {
  for (const auto& c : customers)
    if (c.code == code) return &c;
  return nullptr;
}

}  // namespace

std::vector<Joined> join(const std::vector<Order>& orders, const std::vector<Customer>& customers) {
  std::vector<Joined> out;
  for (const auto& o : orders) {
    Joined j{o, "", ""};
    if (const Customer* c = find_customer(customers, o.customer)) {
      j.name = c->name;
      j.tier = c->tier;
    }
    out.push_back(j);
  }
  return out;
}
