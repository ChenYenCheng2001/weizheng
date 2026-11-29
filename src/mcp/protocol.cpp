// MCP over stdio: newline-delimited JSON-RPC 2.0. stdout carries protocol messages only.

#include <signal.h>

#include <cstdio>
#include <iostream>
#include <memory>
#include <string>

#include "../ops.hpp"

namespace wz {

json mcp_tool_list();                                                                    // tools.cpp
json mcp_call_tool(std::unique_ptr<Db>& db, const std::string& db_path, const json& params);  // tools.cpp

namespace {

constexpr const char* kVersions[] = {"2025-06-18", "2025-03-26", "2024-11-05"};

constexpr const char* kInstructions =
    "weizheng observes real program behaviour natively and keeps every run in SQLite, so you never need to "
    "hold reports in context. Measure a workload with collect. Compare labeled baseline and candidate runs with diff, "
    "or in the same call with collect compare=<baseline> (also reports whether stdout is byte-identical). "
    "One collect can build, measure, show stdout and compare: setup=[build argv], command=[program], "
    "compare=<baseline label>. Use it instead of shell timing (time, /usr/bin/time, repeat loops) and instead "
    "of re-running programs to compare their output: a typical loop is collect(setup, label=baseline) -> edit -> "
    "collect(setup, compare=baseline). "
    "When profiling is available, use hot functions and targeted heap or CUDA measurements for more detail. "
    "Lines starting with '?' are explicit unknowns (unsupported/denied/unknown), never zeros. "
    "query trace=<metric> shows definition, source, fidelity, error and time base.";

json error(const json& id, int code, const std::string& msg) {
  return {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", msg}}}};
}

json handle(const json& req, std::unique_ptr<Db>& db, const std::string& db_path) {
  if (!req.is_object() || req.value("jsonrpc", "") != "2.0" || !req.contains("method") || !req["method"].is_string())
    return error(req.is_object() ? req.value("id", json()) : json(), -32600, "invalid request");
  const std::string method = req["method"];
  const bool notification = !req.contains("id");
  const json id = notification ? json() : req["id"];
  const json params = req.value("params", json::object());
  if (notification) return nullptr;  // initialized, cancelled, ...: nothing to answer
  try {
    if (method == "initialize") {
      std::string v = kVersions[0];
      const std::string asked = params.value("protocolVersion", "");
      for (const char* s : kVersions)
        if (asked == s) v = s;
      return {{"jsonrpc", "2.0"},
              {"id", id},
              {"result",
               {{"protocolVersion", v},
                {"capabilities", {{"tools", {{"listChanged", false}}}}},
                {"serverInfo", {{"name", "weizheng"}, {"version", WZ_VERSION}}},
                {"instructions", kInstructions}}}};
    }
    if (method == "ping") return {{"jsonrpc", "2.0"}, {"id", id}, {"result", json::object()}};
    if (method == "tools/list") return {{"jsonrpc", "2.0"}, {"id", id}, {"result", {{"tools", mcp_tool_list()}}}};
    if (method == "tools/call") {
      if (!params.contains("name") || !params["name"].is_string()) return error(id, -32602, "tools/call needs a name");
      return {{"jsonrpc", "2.0"}, {"id", id}, {"result", mcp_call_tool(db, db_path, params)}};
    }
    return error(id, -32601, "method not found: " + method);
  } catch (const std::exception& e) {
    return error(id, -32603, e.what());
  }
}

}  // namespace

int serve_mcp(const std::string& db_path) {
#ifdef SIGPIPE
  signal(SIGPIPE, SIG_IGN);
#endif
  std::unique_ptr<Db> db;  // opened on first tool call
  std::string line;
  while (std::getline(std::cin, line)) {
    if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
    json req = json::parse(line, nullptr, false);
    json resp;
    if (req.is_discarded()) {
      resp = error(nullptr, -32700, "parse error");
    } else if (req.is_array()) {
      resp = json::array();
      for (const auto& r : req)
        if (json one = handle(r, db, db_path); !one.is_null()) resp.push_back(one);
      if (resp.empty()) continue;
    } else {
      resp = handle(req, db, db_path);
      if (resp.is_null()) continue;
    }
    std::cout << resp.dump(-1, ' ', false, json::error_handler_t::replace) << "\n";
    std::cout.flush();
    if (!std::cout) return 1;
    g_interrupted = false;
  }
  return 0;
}

}  // namespace wz
