#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wz {

// Observation state of a value. Anything but Ok carries no value (see schema CHECK).
enum class Status : uint8_t { Ok, Unknown, Unsupported, Denied, Error, NotCollected };

constexpr std::string_view to_string(Status s) {
  constexpr std::string_view n[] = {"ok", "unknown", "unsupported", "denied", "error", "not_collected"};
  return n[static_cast<int>(s)];
}

struct NodeRef {
  std::string kind = "run", key = "run";
  bool operator==(const NodeRef&) const = default;
  auto operator<=>(const NodeRef&) const = default;
};

inline NodeRef run_node() { return {}; }

struct Node {
  NodeRef ref;
  std::string name;
  std::string attrs = "{}";  // JSON object
};

struct MetricValue {
  std::string metric;
  NodeRef node;
  std::optional<double> value;
  Status status = Status::Ok;
  std::string reason;
  int64_t samples = 1;
  std::optional<double> error;
  std::optional<int64_t> t_ns;
};

struct Event {
  NodeRef node;
  std::string kind;  // sample|span|mark
  std::string name;
  int64_t t_ns = 0;
  std::optional<int64_t> dur_ns;
  std::optional<double> value;
  std::string attrs;
};

struct Relation {
  NodeRef src, dst;
  std::string kind;  // child_of|part_of|on_device
  std::string evidence;
};

// What collectors hand back. Collectors never touch the database.
struct Output {
  std::vector<Node> nodes;
  std::vector<MetricValue> metrics;
  std::vector<Event> events;
  std::vector<Relation> relations;
  std::vector<std::string> notes;  // for whoever reads the run, e.g. why hot functions are the interpreter's

  void put(std::string metric, double v, NodeRef node = {}, int64_t samples = 1) {
    MetricValue m;
    m.metric = std::move(metric);
    m.node = std::move(node);
    m.value = v;
    m.samples = samples;
    metrics.push_back(std::move(m));
  }
  void missing(std::string metric, Status s, std::string reason, NodeRef node = {}) {
    MetricValue m;
    m.metric = std::move(metric);
    m.node = std::move(node);
    m.status = s;
    m.reason = std::move(reason);
    m.samples = 0;
    metrics.push_back(std::move(m));
  }
  void node(NodeRef ref, std::string name, std::string attrs = "{}") {
    nodes.push_back({std::move(ref), std::move(name), std::move(attrs)});
  }
  void sample(std::string name, int64_t t_ns, double v, NodeRef node = {}) {
    events.push_back({std::move(node), "sample", std::move(name), t_ns, std::nullopt, v, {}});
  }
};

}  // namespace wz
