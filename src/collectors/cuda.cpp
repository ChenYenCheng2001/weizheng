// CUDA (deep 'cuda'): reads what the CUPTI injection probe (src/probes/cuda.cpp) recorded.
// The probe is loaded by the CUDA driver through CUDA_INJECTION64_PATH; no LD_PRELOAD.

#include <algorithm>
#include <filesystem>
#include <map>

#include "collector.hpp"

namespace wz {

std::string demangle(const std::string& s);  // instruction.cpp

namespace {

constexpr std::string_view kOwn[] = {"cuda.kernel.time", "cuda.kernel.count", "cuda.memcpy.time",
                                     "cuda.memcpy.bytes", "cuda.memcpy.count", "cuda.gpu.active.ratio"};

std::string rest_of(std::istringstream& in) {
  std::string s;
  std::getline(in, s);
  if (!s.empty() && s[0] == ' ') s.erase(0, 1);
  return s;
}

class CudaCollector final : public Collector {
 public:
  std::string_view name() const override { return "cuda"; }
  bool deep() const override { return true; }
  std::span<const std::string_view> metrics() const override { return kOwn; }

  void prepare(std::vector<std::string>& env, const Context& ctx) override {
#ifdef _WIN32
    const std::string lib = ctx.probe_lib_dir + "/wz_cuda.dll";
#else
    const std::string lib = ctx.probe_lib_dir + "/libwz_cuda.so";
#endif
    if (!std::filesystem::exists(lib)) {
      missing_ = "probe not built (needs the CUDA toolkit with CUPTI when building wz)";
      return;
    }
    set_env(env, "CUDA_INJECTION64_PATH", lib);
    set_env(env, "WZ_PROBE_DIR", ctx.probe_dir);
  }

  void finish(const Context& ctx, Output& out) override {
    if (!missing_.empty()) {
      for (auto m : kOwn) out.missing(std::string(m), Status::Unsupported, missing_);
      return;
    }
    struct K {
      double count = 0, ns = 0, min = 1e300, max = 0;
    };
    std::map<std::string, K> kernels;
    std::map<std::string, std::array<double, 3>> copies;  // kind -> count, bytes, ns
    double active_ns = 0, dropped = 0;
    int64_t unflushed_ns = 0;  // Windows: activity after the last flush of the probe is not counted
    int files = 0;
    std::string errors;
    for (const auto& e : std::filesystem::directory_iterator(ctx.probe_dir)) {
      if (e.path().filename().string().rfind("cuda.", 0) != 0) continue;
      auto text = read_file(e.path().string());
      if (!text || text->rfind("wz-cuda 1", 0) != 0) continue;
      ++files;
      std::istringstream lines(*text);
      std::string line;
      int64_t cal_cupti = 0, cal_mono = 0;
      while (std::getline(lines, line)) {
        std::istringstream in(line);
        std::string tag;
        in >> tag;
        if (tag == "calib") {
          in >> cal_cupti >> cal_mono;
        } else if (tag == "kernel") {
          K k;
          in >> k.count >> k.ns >> k.min >> k.max;
          K& acc = kernels[rest_of(in)];
          acc.count += k.count;
          acc.ns += k.ns;
          acc.min = std::min(acc.min, k.min);
          acc.max = std::max(acc.max, k.max);
        } else if (tag == "memcpy") {
          std::string kind;
          double c, b, ns;
          in >> kind >> c >> b >> ns;
          auto& a = copies[kind];
          a[0] += c;
          a[1] += b;
          a[2] += ns;
        } else if (tag == "active") {
          double u;
          in >> u;
          active_ns += u;
        } else if (tag == "flushed") {
          int64_t at = 0;
          in >> at;
          if (ctx.wall_ns > 0) unflushed_ns = std::max(unflushed_ns, ctx.t0 + ctx.wall_ns - at);
        } else if (tag == "dropped") {
          double d;
          in >> d;
          dropped += d;
        } else if (tag == "span") {
          char kind;
          int64_t s, en;
          in >> kind >> s >> en;
          Event ev;
          ev.kind = "span";
          ev.name = kind == 'k' ? "cuda.kernel" : "cuda.memcpy";
          ev.t_ns = s - cal_cupti + cal_mono - ctx.t0;
          ev.dur_ns = en - s;
          ev.attrs = nlohmann::json{{"name", kind == 'k' ? demangle(rest_of(in)) : rest_of(in)}}.dump();
          out.events.push_back(std::move(ev));
        } else if (tag == "error") {
          errors += (errors.empty() ? "" : "; ") + rest_of(in);
        }
      }
    }
    if (files == 0) {
      for (auto m : kOwn)
        out.missing(std::string(m), Status::Unknown,
                    "no CUDA activity observed (target did not initialise CUDA, or injection failed)");
      return;
    }
    if (!errors.empty() && kernels.empty() && copies.empty()) {
      for (auto m : kOwn) out.missing(std::string(m), Status::Error, "CUPTI: " + errors);
      return;
    }
    double kc = 0, kns = 0, mc = 0, mb = 0, mns = 0;
    std::vector<std::pair<double, std::string>> ranked;
    for (auto& [n, k] : kernels) {
      kc += k.count;
      kns += k.ns;
      ranked.push_back({k.ns, n});
    }
    std::sort(ranked.rbegin(), ranked.rend());
    for (std::size_t i = 0; i < ranked.size() && i < ctx.max_nodes; ++i) {
      const K& k = kernels[ranked[i].second];
      const NodeRef ref{"kernel", ranked[i].second};
      out.node(ref, demangle(ranked[i].second),
               nlohmann::json{{"min_s", k.min / 1e9}, {"max_s", k.max / 1e9}}.dump());
      out.put("cuda.kernel.time", k.ns / 1e9, ref);
      out.put("cuda.kernel.count", k.count, ref);
    }
    for (auto& [kind, a] : copies) {
      mc += a[0];
      mb += a[1];
      mns += a[2];
      const NodeRef ref{"memcpy", kind};
      out.node(ref, kind);
      out.put("cuda.memcpy.count", a[0], ref);
      out.put("cuda.memcpy.bytes", a[1], ref);
      out.put("cuda.memcpy.time", a[2] / 1e9, ref);
    }
    std::string note = dropped > 0 ? std::to_string(static_cast<int64_t>(dropped)) + " CUPTI records dropped" : "";
    if (unflushed_ns > 1'000'000)
      note += (note.empty() ? "" : "; ") + std::string("a lower bound: the last ") + std::to_string(unflushed_ns / 1'000'000) +
              " ms before the exit were not flushed (Windows flushes every 100 ms)";
    for (auto [m, v] : {std::pair{"cuda.kernel.time", kns / 1e9}, {"cuda.kernel.count", kc},
                        {"cuda.memcpy.time", mns / 1e9}, {"cuda.memcpy.bytes", mb}, {"cuda.memcpy.count", mc}}) {
      out.put(m, v);
      out.metrics.back().reason = note;
    }
    if (ctx.wall_ns > 0) out.put("cuda.gpu.active.ratio", active_ns / static_cast<double>(ctx.wall_ns));
  }

 private:
  std::string missing_;
};

}  // namespace

CollectorPtr make_cuda_collector() { return std::make_unique<CudaCollector>(); }

}  // namespace wz
