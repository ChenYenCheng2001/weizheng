// A fixed amount of computation that uses little memory; prints its own time.
#include <chrono>
#include <cstdio>
int main() {
  const auto t = std::chrono::steady_clock::now();
  double x = 1;
  for (long i = 0; i < 800000000; ++i) x = x * 1.0000000001 + 1e-9;
  std::printf("T %.6f %g\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(), x);
}
