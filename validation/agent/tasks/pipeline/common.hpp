// Order report: synthetic orders are parsed, matched with customers, grouped, ranked and printed.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Customer {
  std::string code, name, tier;
};

struct Order {
  int64_t id = 0;
  std::string customer, region;
  int64_t cents = 0;
  std::string note;
};

struct Joined {
  Order order;
  std::string name, tier;
};

struct Group {
  std::string key;
  int64_t cents = 0;
  int64_t orders = 0;
  std::vector<std::string> customers;  // distinct, in order of first appearance
};

std::vector<std::string> make_lines(int n);
std::vector<Customer> make_customers(int n);
std::vector<Order> parse(const std::vector<std::string>& lines);
std::vector<Joined> join(const std::vector<Order>& orders, const std::vector<Customer>& customers);
std::vector<Group> aggregate(const std::vector<Joined>& rows);
void rank(std::vector<Group>& groups);
void print_report(const std::vector<Group>& groups, int64_t unmatched);
