cmake_minimum_required(VERSION 3.24)
project(weizheng VERSION 0.4.0 DESCRIPTION "A mirror for coding agents" LANGUAGES C CXX)

if(NOT (CMAKE_SYSTEM_NAME STREQUAL "Linux" OR WIN32 OR APPLE))
  message(FATAL_ERROR "weizheng supports Linux, Windows, and macOS.")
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
# MinGW: on by default. Git Bash puts its own libstdc++ first on PATH, and a wz built against another one won't start.
set(wz_static_default OFF)
if(MINGW)
  set(wz_static_default ON)
endif()
option(WZ_STATIC_RUNTIME "Statically link libstdc++/libgcc into wz" ${wz_static_default})

# Same layout in the build tree as after install: bin/wz, lib/wz/libwz_*.so
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib/wz)

find_package(Threads REQUIRED)

# ---- third_party ----
add_library(wz_sqlite STATIC third_party/sqlite/sqlite3.c)
target_include_directories(wz_sqlite SYSTEM PUBLIC third_party/sqlite)
target_compile_definitions(wz_sqlite PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0
                                             SQLITE_DEFAULT_FOREIGN_KEYS=1)
target_link_libraries(wz_sqlite PUBLIC Threads::Threads)
if(NOT WIN32)
  target_link_libraries(wz_sqlite PUBLIC m)
endif()

add_library(wz_json INTERFACE)
target_include_directories(wz_json SYSTEM INTERFACE third_party/json)

# ---- schema embedded at build time ----
file(READ ${CMAKE_SOURCE_DIR}/schema/001_init.sql WZ_SCHEMA_001)
file(READ ${CMAKE_SOURCE_DIR}/schema/002_output_digest.sql WZ_SCHEMA_002)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/schema/001_init.sql
                                                                ${CMAKE_SOURCE_DIR}/schema/002_output_digest.sql)
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/generated/schema_sql.hpp
     CONTENT "#pragma once\n#include <string_view>\nnamespace wz {\n// Index i upgrades user_version i -> i+1.\ninline constexpr std::string_view kMigrations[] = {\nR\"wzsql(@WZ_SCHEMA_001@)wzsql\",\nR\"wzsql(@WZ_SCHEMA_002@)wzsql\",\n};\n}  // namespace wz\n"
     @ONLY)

# ---- what `wz --rules` prints ----
file(READ ${CMAKE_SOURCE_DIR}/agent/wz.md WZ_AGENT_RULES)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/agent/wz.md)
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/generated/agent_rules.hpp
     CONTENT "#pragma once\nnamespace wz {\ninline constexpr char kAgentRules[] = R\"wzmd(@WZ_AGENT_RULES@)wzmd\";\n}  // namespace wz\n"
     @ONLY)

# ---- warnings (own code only) ----
add_library(wz_warnings INTERFACE)
if(MSVC)
  target_compile_options(wz_warnings INTERFACE /W4 /utf-8 $<$<BOOL:${WZ_WERROR}>:/WX>)
else()
  target_compile_options(wz_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion
                                             $<$<CXX_COMPILER_ID:GNU>:-Wno-maybe-uninitialized>
                                             $<$<BOOL:${WZ_WERROR}>:-Werror>)
endif()

# ---- core (shared by CLI and MCP) ----
add_library(wz_core STATIC
  src/budget.cpp src/clock.cpp src/collect.cpp src/db.cpp src/diff.cpp src/query.cpp src/cli.cpp
  src/mcp/protocol.cpp src/mcp/tools.cpp)
if(WIN32)
  target_sources(wz_core PRIVATE src/native_windows.cpp src/command_windows.cpp src/observe_windows.cpp src/perf_windows.cpp src/profile_windows.cpp
    src/collectors/gpu.cpp src/collectors/energy.cpp src/collectors/cuda.cpp src/collectors/alloc.cpp)
  # Detours (MIT, third_party/detours): starts a program with the heap probe in its imports.
  add_library(wz_detours STATIC third_party/detours/creatwth.cpp third_party/detours/detours.cpp third_party/detours/disasm.cpp
    third_party/detours/image.cpp third_party/detours/modules.cpp)
  target_include_directories(wz_detours SYSTEM PUBLIC third_party/detours)
  target_link_libraries(wz_core PRIVATE psapi iphlpapi dbghelp wz_detours)
elseif(APPLE)
  target_sources(wz_core PRIVATE src/native_macos.cpp)
else()
  target_sources(wz_core PRIVATE src/target.cpp
    src/collectors/cpu.cpp src/collectors/memory.cpp src/collectors/alloc.cpp src/collectors/gpu.cpp src/collectors/cuda.cpp
    src/collectors/os.cpp src/collectors/io.cpp src/collectors/network.cpp src/collectors/energy.cpp
    src/collectors/instruction.cpp)
endif()
target_include_directories(wz_core PUBLIC src ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(wz_core PUBLIC wz_sqlite wz_json ${CMAKE_DL_LIBS} PRIVATE wz_warnings)
target_compile_definitions(wz_core PUBLIC WZ_VERSION="${PROJECT_VERSION}")

add_executable(wz src/main.cpp)
target_link_libraries(wz PRIVATE wz_core wz_warnings)
if(MINGW)
  target_link_options(wz PRIVATE -municode)
endif()
if(WZ_STATIC_RUNTIME AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  if(WIN32)
    target_link_options(wz PRIVATE -static)
  else()
    target_link_options(wz PRIVATE -static-libstdc++ -static-libgcc)
  endif()
endif()
install(TARGETS wz RUNTIME DESTINATION bin)

if(WZ_BUILD_PROBES AND (CMAKE_SYSTEM_NAME STREQUAL "Linux" OR WIN32))
  add_subdirectory(src/probes)
endif()

if(WZ_BUILD_TESTS)
  enable_testing()
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_subdirectory(benchmarks)
  endif()
  add_subdirectory(tests)
endif()
