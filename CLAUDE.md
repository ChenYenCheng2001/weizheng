# **weizheng — 最終架構收斂**

**A mirror for coding agents.**

一個輕量、原生、可追溯的效能觀測工具，讓 Agent 以最低的工具調用與 Context 成本持續優化程式。

## **1. 核心架構**

```
CLI / MCP
    │
    ├── collect → Native Collectors → SQLite
    ├── query   → SQLite
    └── diff    → SQLite
```

只有三個核心操作：

| 操作        | 職責                |
| --------- | ----------------- |
| `collect` | 觀測並保存真實程式行為       |
| `query`   | 查詢、排序、聚合、追溯       |
| `diff`    | 比較效能變化與 Trade-off |

不設 Analysis Engine，不推論根因，不自動修改程式。推理與優化交給 Agent。

## **2. 資料夾結構**

```
weizheng/
├── README.md
├── AGENTS.md
├── CLAUDE.md
├── LICENSE
├── CMakeLists.txt
├── .gitignore
│
├── src/
│   ├── main.cpp
│   ├── cli.cpp
│   ├── types.hpp
│   ├── metrics.hpp
│   ├── collect.cpp
│   ├── query.cpp
│   ├── diff.cpp
│   ├── db.cpp
│   ├── target.cpp
│   ├── budget.cpp
│   ├── clock.cpp
│   │
│   ├── mcp/
│   │   ├── protocol.cpp
│   │   └── tools.cpp
│   │
│   ├── collectors/
│   │   ├── collector.hpp
│   │   ├── cpu.cpp
│   │   ├── memory.cpp
│   │   ├── gpu.cpp
│   │   ├── cuda.cpp
│   │   ├── os.cpp
│   │   ├── io.cpp
│   │   ├── network.cpp
│   │   ├── energy.cpp
│   │   └── instruction.cpp
│   │
│   └── probes/
│       ├── CMakeLists.txt
│       ├── cuda.cpp
│       ├── allocator.cpp
│       └── bpf/
│
├── schema/
│   └── 001_init.sql
│
├── third_party/
│   ├── sqlite/
│   └── json/
│
├── tests/
├── benchmarks/
├── validation/
│
├── docs/
│   ├── SPEC.md
│   ├── BACKLOG.md
│   └── adr/
│
└── .github/
    └── workflows/
        └── ci.yml
```

這是目標結構，不是初始化清單。檔案與目錄隨實際功能建立，標頭檔按需放在對應原始碼旁。

## **3. Tech Stack**

| 層級              | 技術                     |
| --------------- | ---------------------- |
| Language        | C++20 / STL            |
| Database        | SQLite Amalgamation    |
| Metric Registry | C++ `constexpr`        |
| Serialization   | nlohmann/json          |
| Agent Interface | MCP JSON-RPC / stdio   |
| CLI             | `wz`                   |
| CPU             | perf_event_open、procfs |
| GPU             | NVML、CUPTI             |
| Kernel          | eBPF / libbpf          |
| Instruction     | PMU、PTX、SASS、Assembly  |
| Build           | CMake / Ninja          |
| Test            | CTest                  |
| Platform        | Linux + NVIDIA 優先      |
| License         | Apache 2.0             |

GPU、eBPF 等依賴皆為選配。缺少依賴或權限不影響核心功能。

## **4. Metric Registry**

直接採用編譯期定義，不使用外部 JSON Registry。

```
struct MetricDef {
    std::string_view id, parent, unit, source, scope;
    Type type;
    Agg agg;
    Direction dir;
    Fidelity fidelity;

    uint32_t version = 1;
    std::string_view capacity_ref = {};
    std::string_view limitations = {};
};

inline constexpr MetricDef kMetrics[] = {
    {"gpu.memory.used.sampled_max",
     "gpu.memory", "bytes", "nvml", "device",
     Type::Gauge, Agg::Max,
     Direction::Lower, Fidelity::Sampled},
};
```

編譯期驗證定義，執行期記錄數值與觀測狀態，SQLite 保存歷史定義快照。

## **5. 資料模型**

只保留六張核心資料表作為初始設計。

| Table         | 職責                  |
| ------------- | ------------------- |
| `runs`        | 實驗、環境、版本、觀測條件       |
| `metric_defs` | 版本化指標定義             |
| `metrics`     | 實際觀測數值              |
| `nodes`       | 資源、程序、函式、Kernel 等實體 |
| `events`      | 時間序列與生命週期           |
| `relations`   | 跨層關係與追溯證據           |

使用 SQLite 原生 Index、Join、Recursive CTE、Transaction、`PRAGMA user_version`。

不自行實作資料庫、Graph Engine 或 ORM。

## **6. Agent 使用體驗**

預設查詢策略：**最淺層全面觀測，最嚴重分支深入展開。**

所有資料保留在 SQLite，Agent 不需要在 Context 中保存完整報表，也不需要理解各種底層工具的操作方式。

## **7. 不可違反的架構原則**

| 原則                   | 約束                  |
| -------------------- | ------------------- |
| Behavioral Fidelity  | 指標必須反映真實行為與價值       |
| Actionable Depth     | 觀測至軟體能直接或間接優化的深度    |
| Native First         | 優先使用底層原生介面          |
| Database First       | 資料持久化，不依賴 Agent 記憶  |
| Low Context          | 最小化回傳量與工具調用         |
| Explicit Unknowns    | 未觀測、未知、不支援不得視為正常    |
| Security             | MCP 不提升權限，所有操作受預算限制 |
| Traceability         | 數據可追溯來源、定義、時間與誤差    |
| Minimal Architecture | 沒有實際需求就不新增抽象        |

Collector 不直接存取 DB；Probe 獨立建置；CLI 與 MCP 共用核心函式；跨來源時間戳必須校準。

## **8. 開發順序**

| 階段 | 完成目標                               |
| -- | ---------------------------------- |
| P0 | 安全的 Collect / Query / Diff 完整循環    |
| P1 | CPU、RAM、VRAM、Time 基礎全面觀測           |
| P2 | CUPTI、PMU、Allocation、Timeline 深層觀測 |
| P3 | 擴充可操作指標、資源帳目與觀測盲區驗證                |
| P4 | Agent 效率、Token、工具調用對照實驗            |
| P5 | 正式開源發布                             |

視覺化、完整 Agent Session 觀測、高權限 Helper 延後，避免核心架構膨脹。

## **9. 正式發布驗收**

必須透過實驗證明，相較於 Agent 直接使用現有工具，weizheng 能夠：

- 降低 Token 消耗與工具調用次數。
- 縮短完整效能優化循環。
- 取得相同或更好的有效優化結果。
- 發現已定義的效能 Trade-off 與回歸。
- 維持數據正確性、可追溯性與低觀測開銷。

具體效能門檻、Metric Schema 細節、權限 Helper 與 Probe IPC 尚未驗證，不在此階段過早定案。

**weizheng 的核心就是 Native Collectors + SQLite + MCP。**

功能追求全面，架構追求極簡。