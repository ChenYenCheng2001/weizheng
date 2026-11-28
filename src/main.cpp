#include <signal.h>

#include "ops.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace wz {
int cli_main(int argc, char** argv);
}

namespace {
void on_signal(int) { wz::g_interrupted = true; }  // collect stops the target and still records the run
}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** wide_argv) {
  std::vector<std::string> utf8;
  utf8.reserve(static_cast<std::size_t>(argc));
  for (int i = 0; i < argc; ++i) {
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide_argv[i], -1, nullptr, 0, nullptr, nullptr);
    if (size == 0) return 125;
    std::string arg(static_cast<std::size_t>(size), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide_argv[i], -1, arg.data(), size, nullptr, nullptr) == 0)
      return 125;
    arg.pop_back();
    utf8.push_back(std::move(arg));
  }
  std::vector<char*> argv;
  for (auto& arg : utf8) argv.push_back(arg.data());
  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);
  return wz::cli_main(argc, argv.data());
}
#else
int main(int argc, char** argv) {
  struct sigaction sa {};
  sa.sa_handler = on_signal;
  sigemptyset(&sa.sa_mask);
  sigaction(SIGINT, &sa, nullptr);
  sigaction(SIGTERM, &sa, nullptr);
  return wz::cli_main(argc, argv);
}
#endif
