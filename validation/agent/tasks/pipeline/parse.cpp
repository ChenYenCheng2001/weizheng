// "O12;C000034;north;1999;gift urgent" -> Order
#include <cctype>

#include "common.hpp"

namespace {

std::vector<std::string> split(std::string line, char sep) {
  std::vector<std::string> out;
  size_t at;
  while ((at = line.find(sep)) != std::string::npos) {
    out.push_back(line.substr(0, at));
    line = line.substr(at + 1);
  }
  out.push_back(line);
  return out;
}

std::string upper(const std::string& s) {
  std::string out;
  for (char c : s) out = out + static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return out;
}

}  // namespace

std::vector<Order> parse(const std::vector<std::string>& lines) {
  std::vector<Order> out;
  for (const auto& line : lines) {
    const auto f = split(line, ';');
    Order o;
    o.id = std::stoll(f[0].substr(1));
    o.customer = f[1];
    o.region = f[2];
    o.cents = std::stoll(f[3]);
    o.note = upper(f[4]);
    out.push_back(o);
  }
  return out;
}
