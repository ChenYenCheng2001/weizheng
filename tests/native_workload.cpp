// Portable workloads with a known answer for native_fidelity.py (wz-bench is Linux-only).
//   native_workload cpu THREADS MS | mem MB MS | io MB FILE | spawn CHILDREN MS | hot MS | threads N MS | idle MS
//   native_workload outside MODE ARGS...    (runs the mode in a child outside the job, where the job allows it; exit 4 = not possible)
//   native_workload gpu MB MS    (D3D11 buffers copied back and forth; exit 3 = no hardware GPU)

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>
#include <dxgi.h>
#include <windows.h>
#endif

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

#ifdef _WIN32
int gpu(long mb, long ms) {
  const HMODULE dll = LoadLibraryW(L"d3d11.dll");
  const auto create = dll ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(reinterpret_cast<void*>(GetProcAddress(dll, "D3D11CreateDevice"))) : nullptr;
  ID3D11Device* device = nullptr;
  ID3D11DeviceContext* context = nullptr;
  if (!create || FAILED(create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)))
    return 3;
  // Without a GPU the "hardware" device is Microsoft's software renderer, which has no GPU memory.
  IDXGIDevice* dxgi = nullptr;
  IDXGIAdapter* adapter = nullptr;
  DXGI_ADAPTER_DESC desc{};
  if (FAILED(device->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&dxgi))) ||
      FAILED(dxgi->GetAdapter(&adapter)) || FAILED(adapter->GetDesc(&desc)) || desc.VendorId == 0x1414)
    return 3;
  std::vector<ID3D11Buffer*> buffers;
  for (long left = mb; left > 0; left -= 64) {
    D3D11_BUFFER_DESC d{};
    d.ByteWidth = 64u << 20;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    ID3D11Buffer* b = nullptr;
    if (FAILED(device->CreateBuffer(&d, nullptr, &b))) return 3;
    buffers.push_back(b);
  }
  const auto end = Clock::now() + std::chrono::milliseconds(ms);
  while (Clock::now() < end) {
    for (std::size_t i = 0; i < buffers.size(); ++i) context->CopyResource(buffers[i], buffers[(i + 1) % buffers.size()]);
    context->Flush();
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return 0;
}
#endif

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
#ifdef _WIN32
  } else if (mode == "outside") {
    std::string cmd = "\"" + std::string(argv[0]) + "\"";
    for (int i = 2; i < argc; ++i) cmd += std::string(" ") + argv[i];
    STARTUPINFOA start{};
    start.cb = sizeof start;
    PROCESS_INFORMATION child{};
    if (!CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_BREAKAWAY_FROM_JOB, nullptr, nullptr, &start, &child)) return 4;
    WaitForSingleObject(child.hProcess, INFINITE);
#endif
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
#ifdef _WIN32
  } else if (mode == "gpu") {
    return gpu(number(2), number(3));
#endif
  } else if (mode == "idle") {
    std::this_thread::sleep_for(std::chrono::milliseconds(number(2)));
  } else {
    return 2;
  }
  return 0;
}
