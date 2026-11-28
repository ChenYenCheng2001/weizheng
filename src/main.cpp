#include <signal.h>

#include "ops.hpp"

namespace wz {
int cli_main(int argc, char** argv);
}

namespace {
void on_signal(int) { wz::g_interrupted = true; }  // collect stops the target and still records the run
}  // namespace

int main(int argc, char** argv) {
  struct sigaction sa {};
  sa.sa_handler = on_signal;
  sigemptyset(&sa.sa_mask);
  sigaction(SIGINT, &sa, nullptr);
  sigaction(SIGTERM, &sa, nullptr);
  return wz::cli_main(argc, argv);
}
