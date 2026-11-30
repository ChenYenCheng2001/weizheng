// Work in proportion to one number: arithmetic, memory traffic and small allocations, as programs mix them.
//   workload @FILE     FILE holds the units (about 3 ms per unit)
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

int main(int argc, char** argv) {
  double units = 1;
  if (argc > 1 && argv[1][0] == '@') {  // the amount of work, from a file, so the command stays the same
    if (std::FILE* f = std::fopen(argv[1] + 1, "r")) {
      char t[64] = "";
      std::fgets(t, sizeof t, f);
      units = std::atof(t);
      std::fclose(f);
    }
  }
  std::vector<double> data(1 << 19, 1.0);  // 4 MiB
  double x = 1;
  std::size_t total = 0;
  for (long long i = 0; i < static_cast<long long>(units * 100); ++i) {
    for (int k = 0; k < 4000; ++k) x = x * 1.0000001 + 1e-9;
    for (std::size_t k = static_cast<std::size_t>(i) % 64; k < data.size(); k += 64) data[k] += x;
    std::string s;
    for (int k = 0; k < 200; ++k) s += std::to_string(k);
    total += s.size();
  }
  double sum = 0;
  for (double d : data) sum += d;
  std::printf("%zu %.3f\n", total, sum / static_cast<double>(data.size()));
  return 0;
}
