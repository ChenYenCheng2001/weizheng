// Task program: multiply two N x N matrices and print a checksum.
#include <cstdio>
#include <cstdlib>
#include <vector>

static void multiply(const std::vector<float>& a, const std::vector<float>& b, std::vector<float>& c, int n) {
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) {
      float s = 0;
      for (int k = 0; k < n; ++k) s += a[i * n + k] * b[k * n + j];
      c[i * n + j] = s;
    }
}

int main(int argc, char** argv) {
  const int n = argc > 1 ? std::atoi(argv[1]) : 1024;
  std::vector<float> a(static_cast<size_t>(n) * n), b(a.size()), c(a.size());
  for (size_t i = 0; i < a.size(); ++i) {
    a[i] = static_cast<float>(i % 7) * 0.5f;
    b[i] = static_cast<float>(i % 5) * 0.25f;
  }
  multiply(a, b, c, n);
  double sum = 0;
  for (float x : c) sum += x;
  std::printf("checksum %.6e\n", sum);
  return 0;
}
