// Portable workloads with a known answer for native_fidelity.py (wz-bench is Linux-only).
//   native_workload cpu THREADS MS | mem MB MS | io MB FILE | spawn CHILDREN MS | hot MS | threads N MS | idle MS

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#ifdef _MSC_VER
#define NOINLINE __declspec(noinline)
#else
#define NOINLINE __attribute__((noinline))
#endif

namespace {
using Clock = std::chrono::steady_clock;
volatile double g_sink = 1;

void spin(long ms) {
  const auto end = Clock::now() + std::chrono::milliseconds(ms);
  while (Clock::now() < end)
    for (int i = 0; i < 10000; ++i) g_sink = g_sink * 1.0000001 + 1e-9;
}
}  // namespace

// Same loop body, 3:1 iterations; different constants so that they are not folded into one function.
NOINLINE void hot_a() {
  for (int i = 0; i < 300000; ++i) g_sink = g_sink * 1.0000001 + 1e-9;
}
NOINLINE void hot_b() {
  for (int i = 0; i < 100000; ++i) g_sink = g_sink * 1.0000002 + 2e-9;
}

int main(int argc, char** argv) {
  auto number = [&](int i) { return i < argc ? std::atol(argv[i]) : 0L; };
  const std::string mode = argc > 1 ? argv[1] : "";
  if (mode == "cpu") {
    std::vector<std::thread> v;
    for (long i = 0; i < number(2); ++i) v.emplace_back(spin, number(3));
    for (auto& t : v) t.join();
  } else if (mode == "mem") {
    std::vector<char> data(static_cast<std::size_t>(number(2)) << 20);
    for (std::size_t i = 0; i < data.size(); i += 4096) data[i] = static_cast<char>(i);
    std::this_thread::sleep_for(std::chrono::milliseconds(number(3)));
    std::printf("%d\n", data[data.size() / 2]);
  } else if (mode == "io") {
    const std::vector<char> block(1 << 20, 'x');
    std::FILE* f = std::fopen(argv[3], "wb");
    if (!f) return 1;
    std::setvbuf(f, nullptr, _IONBF, 0);
    for (long i = 0; i < number(2); ++i)
      if (std::fwrite(block.data(), 1, block.size(), f) != block.size()) return 1;
    std::fclose(f);
  } else if (mode == "spawn") {
    std::vector<std::thread> v;
    for (long i = 0; i < number(2); ++i)
      v.emplace_back([&] {
        // cmd.exe strips one pair of quotes around the whole line, so quote twice for paths with spaces.
        std::string cmd = "\"" + std::string(argv[0]) + "\" cpu 1 " + argv[3];
#ifdef _WIN32
        cmd = "\"" + cmd + "\"";
#endif
        if (std::system(cmd.c_str()) != 0) std::exit(1);
      });
    for (auto& t : v) t.join();
  } else if (mode == "hot") {
    const auto end = Clock::now() + std::chrono::milliseconds(number(2));
    while (Clock::now() < end) {
      hot_a();
      hot_b();
    }
  } else if (mode == "threads") {
    std::vector<std::thread> v;
    for (long i = 0; i < number(2); ++i)
      v.emplace_back([&] { std::this_thread::sleep_for(std::chrono::milliseconds(number(3))); });
    for (auto& t : v) t.join();
  } else if (mode == "idle") {
    std::this_thread::sleep_for(std::chrono::milliseconds(number(2)));
  } else {
    return 2;
  }
  return 0;
}
