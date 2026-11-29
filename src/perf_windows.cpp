#include "perf_windows.hpp"

#include <cstring>

namespace wz {
namespace {

// Layouts of <perflib.h>, which not every toolchain ships with the consumer functions.
struct DataHeader {
  ULONG total, counters;
  LONGLONG stamp, time_100ns, frequency;
  SYSTEMTIME system_time;
};
struct CounterHeader {
  ULONG status, type, size, reserved;
};
struct CounterIdentifier {
  GUID set;
  ULONG status, size, counter, instance, index, reserved;
};
struct MultiInstances {
  ULONG total, count;
};
struct InstanceHeader {
  ULONG size, id;  // followed by the name
};
struct CounterData {
  ULONG data_size, size;  // followed by the value
};
constexpr ULONG kMultipleInstances = 4, kAnyInstance = 0xFFFFFFFF;

struct Api {
  ULONG(WINAPI* open)(LPCWSTR, HANDLE*) = nullptr;
  ULONG(WINAPI* close)(HANDLE) = nullptr;
  ULONG(WINAPI* add)(HANDLE, CounterIdentifier*, DWORD) = nullptr;
  ULONG(WINAPI* query)(HANDLE, DataHeader*, DWORD, DWORD*) = nullptr;
  bool ok() const { return open && close && add && query; }
};

const Api& api() {
  static const Api instance = [] {
    Api a;
    if (HMODULE m = LoadLibraryExW(L"advapi32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
      auto load = [&](auto& f, const char* name) {
        f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(m, name)));
      };
      load(a.open, "PerfOpenQueryHandle");
      load(a.close, "PerfCloseQueryHandle");
      load(a.add, "PerfAddCounters");
      load(a.query, "PerfQueryCounterData");
    }
    return a;
  }();
  return instance;
}

}  // namespace

PerfCounter::PerfCounter(const GUID& counter_set, ULONG counter) {
  if (!api().ok() || api().open(nullptr, &query_) != ERROR_SUCCESS) {
    query_ = nullptr;
    return;
  }
  struct {
    CounterIdentifier id;
    wchar_t instance[4];
  } request{};
  static_assert(sizeof request == sizeof(CounterIdentifier) + 8);
  request.id.set = counter_set;
  request.id.size = sizeof request;
  request.id.counter = counter;
  request.id.instance = kAnyInstance;
  request.instance[0] = L'*';
  if (api().add(query_, &request.id, sizeof request) != ERROR_SUCCESS || request.id.status != ERROR_SUCCESS) {
    api().close(query_);
    query_ = nullptr;
  }
}

PerfCounter::~PerfCounter() {
  if (query_) api().close(query_);
}

std::optional<std::vector<std::pair<std::wstring, long long>>> PerfCounter::read() {
  if (!query_) return std::nullopt;
  if (buffer_.empty()) buffer_.resize(1 << 16);
  DWORD used = 0;
  ULONG rc;
  while ((rc = api().query(query_, reinterpret_cast<DataHeader*>(buffer_.data()), static_cast<DWORD>(buffer_.size()), &used)) ==
             ERROR_NOT_ENOUGH_MEMORY &&
         buffer_.size() < (1u << 24))
    buffer_.resize(buffer_.size() * 4);
  if (rc != ERROR_SUCCESS || used < sizeof(DataHeader) + sizeof(CounterHeader)) return std::nullopt;

  std::size_t at = sizeof(DataHeader);
  auto take = [&](auto& out) {
    if (at + sizeof out > used) return false;
    std::memcpy(&out, buffer_.data() + at, sizeof out);
    return true;
  };
  std::vector<std::pair<std::wstring, long long>> values;
  CounterHeader header{};
  MultiInstances instances{};
  if (!take(header) || header.status != ERROR_SUCCESS) return std::nullopt;
  if (header.type != kMultipleInstances) return values;  // the set exists and has no instance right now
  at += sizeof header;
  if (!take(instances)) return std::nullopt;
  at += sizeof instances;
  for (ULONG i = 0; i < instances.count; ++i) {
    InstanceHeader ih{};
    if (!take(ih) || ih.size < sizeof ih || at + ih.size > used) return std::nullopt;
    std::wstring name((ih.size - sizeof ih) / sizeof(wchar_t), L'\0');
    std::memcpy(name.data(), buffer_.data() + at + sizeof ih, name.size() * sizeof(wchar_t));
    name.resize(wcsnlen(name.c_str(), name.size()));
    at += ih.size;
    CounterData data{};
    if (!take(data) || data.size < sizeof data || at + data.size > used) return std::nullopt;
    long long value = 0;
    if (data.data_size == sizeof value && data.size >= sizeof data + sizeof value) {
      std::memcpy(&value, buffer_.data() + at + sizeof data, sizeof value);
      values.emplace_back(std::move(name), value);
    }
    at += data.size;
  }
  return values;
}

std::optional<double> package_energy_joules() {
  static PerfCounter meter(kEnergyMeter, kEnergyMeterEnergy);
  const auto values = meter.read();
  if (!values) return std::nullopt;
  double joules = 0;
  bool any = false;
  for (const auto& [name, value] : *values) {  // RAPL_Package0_PKG, next to its cores and a total
    if (name.find(L"RAPL_Package") != 0 || name.size() < 4 || name.compare(name.size() - 4, 4, L"_PKG") != 0) continue;
    joules += static_cast<double>(value) * 3.6e-9;
    any = true;
  }
  return any ? std::optional(joules) : std::nullopt;
}

}  // namespace wz
