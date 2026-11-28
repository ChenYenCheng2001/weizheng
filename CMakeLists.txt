cmake_minimum_required(VERSION 3.24)
project(weizheng VERSION 0.1.0 DESCRIPTION "A mirror for coding agents" LANGUAGES C CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "weizheng targets Linux (procfs, perf_event_open, NVML).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(WZ_BUILD_TESTS "Build tests, benchmarks and validation" ON)
option(WZ_BUILD_PROBES "Build injection probes (alloc; cuda when CUPTI is found)" ON)
option(WZ_WERROR "Treat warnings as errors" OFF)
option(WZ_STATIC_RUNTIME "Statically link libstdc++/libgcc into wz" OFF)

# Same layout in the build tree as after install: bin/wz, lib/wz/libwz_*.so
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib/wz)

find_package(Threads REQUIRED)

# ---- third_party ----
add_library(wz_sqlite STATIC third_party/sqlite/sqlite3.c)
target_include_directories(wz_sqlite SYSTEM PUBLIC third_party/sqlite)
target_compile_definitions(wz_sqlite PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0
                                             SQLITE_DEFAULT_FOREIGN_KEYS=1)
target_link_libraries(wz_sqlite PUBLIC Threads::Threads m)

add_library(wz_json INTERFACE)
target_include_directories(wz_json SYSTEM INTERFACE third_party/json)

# ---- schema embedded at build time ----
file(READ ${CMAKE_SOURCE_DIR}/schema/001_init.sql WZ_SCHEMA_001)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/schema/001_init.sql)
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/generated/schema_sql.hpp
     CONTENT "#pragma once\n#include <string_view>\nnamespace wz {\n// Index i upgrades user_version i -> i+1.\ninline constexpr std::string_view kMigrations[] = {\nR\"wzsql(@WZ_SCHEMA_001@)wzsql\",\n};\n}  // namespace wz\n"
     @ONLY)

# ---- warnings (own code only) ----
add_library(wz_warnings INTERFACE)
target_compile_options(wz_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion
                                             $<$<CXX_COMPILER_ID:GNU>:-Wno-maybe-uninitialized>
                                             $<$<BOOL:${WZ_WERROR}>:-Werror>)

# ---- core (shared by CLI and MCP) ----
add_library(wz_core STATIC
  src/budget.cpp src/clock.cpp src/collect.cpp src/db.cpp src/diff.cpp src/query.cpp src/target.cpp src/cli.cpp
  src/mcp/protocol.cpp src/mcp/tools.cpp
  src/collectors/cpu.cpp src/collectors/memory.cpp src/collectors/gpu.cpp src/collectors/cuda.cpp
  src/collectors/os.cpp src/collectors/io.cpp src/collectors/network.cpp src/collectors/energy.cpp
  src/collectors/instruction.cpp)
target_include_directories(wz_core PUBLIC src ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(wz_core PUBLIC wz_sqlite wz_json ${CMAKE_DL_LIBS} PRIVATE wz_warnings)
target_compile_definitions(wz_core PUBLIC WZ_VERSION="${PROJECT_VERSION}")

add_executable(wz src/main.cpp)
target_link_libraries(wz PRIVATE wz_core wz_warnings)
if(WZ_STATIC_RUNTIME AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  target_link_options(wz PRIVATE -static-libstdc++ -static-libgcc)
endif()
install(TARGETS wz RUNTIME DESTINATION bin)

if(WZ_BUILD_PROBES)
  add_subdirectory(src/probes)
endif()

if(WZ_BUILD_TESTS)
  enable_testing()
  add_subdirectory(benchmarks)
  add_subdirectory(tests)
endif()
