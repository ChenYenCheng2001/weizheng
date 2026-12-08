if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_test(NAME native_smoke COMMAND Python3::Interpreter
           ${CMAKE_CURRENT_SOURCE_DIR}/native_smoke.py $<TARGET_FILE:wz>)
  set_tests_properties(native_smoke PROPERTIES TIMEOUT 60)
  if(WIN32)
    add_executable(native_workload native_workload.cpp)
    target_link_libraries(native_workload PRIVATE Threads::Threads)
    if(MSVC)  # a PDB, as a profiled program would have
      target_compile_options(native_workload PRIVATE /Zi /O2)
      target_link_options(native_workload PRIVATE /DEBUG)
    elseif(WZ_STATIC_RUNTIME)
      target_link_options(native_workload PRIVATE -static)
    endif()
    add_test(NAME native_fidelity COMMAND Python3::Interpreter
             ${CMAKE_CURRENT_SOURCE_DIR}/native_fidelity.py $<TARGET_FILE:wz> $<TARGET_FILE:native_workload>)
    set_tests_properties(native_fidelity PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE LABELS validation)
    add_test(NAME native_python COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/native_python.py $<TARGET_FILE:wz>)
    set_tests_properties(native_python PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE LABELS validation SKIP_RETURN_CODE 77)
    # wz whose job lets a program start others outside it, as Windows does with Microsoft Store programs.
    add_executable(wz_breakaway ${PROJECT_SOURCE_DIR}/src/main.cpp ${PROJECT_SOURCE_DIR}/src/native_windows.cpp)
    target_link_libraries(wz_breakaway PRIVATE wz_core wz_warnings)
    target_compile_definitions(wz_breakaway PRIVATE WZ_TEST_BREAKAWAY)
    if(MINGW)
      target_link_options(wz_breakaway PRIVATE -municode)
    endif()
    if(WZ_STATIC_RUNTIME AND NOT MSVC)
      target_link_options(wz_breakaway PRIVATE -static)
    endif()
    add_test(NAME native_outside COMMAND Python3::Interpreter
             ${CMAKE_CURRENT_SOURCE_DIR}/native_outside.py $<TARGET_FILE:wz_breakaway> $<TARGET_FILE:native_workload>)
    set_tests_properties(native_outside PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE LABELS validation)
  endif()
  return()
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")  # Python functions through CPython's perf trampolines (3.12 and later)
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_FOUND)
    add_test(NAME native_python COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/native_python.py $<TARGET_FILE:wz>)
    set_tests_properties(native_python PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE LABELS validation SKIP_RETURN_CODE 77)
  endif()
endif()

add_executable(wz_tests test_core.cpp)
target_link_libraries(wz_tests PRIVATE wz_core wz_warnings)
add_test(NAME core COMMAND wz_tests)

add_test(NAME cli_version COMMAND wz --version)
set_tests_properties(cli_version PROPERTIES PASS_REGULAR_EXPRESSION "^wz ${PROJECT_VERSION} ")

add_test(NAME mcp_stdio COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/mcp_smoke.sh $<TARGET_FILE:wz>)
add_test(NAME run_smoke COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/run_smoke.sh $<TARGET_FILE:wz>)

# Validation against workloads with known ground truth (exit 77 = skipped: capability absent).
foreach(case cpu mem io spawn hot hot_short hot_fork alloc gpu blindspots)
  add_test(NAME validation.${case}
           COMMAND bash ${PROJECT_SOURCE_DIR}/validation/fidelity.sh ${case} $<TARGET_FILE:wz> $<TARGET_FILE:wz-bench>)
  set_tests_properties(validation.${case} PROPERTIES LABELS validation SKIP_RETURN_CODE 77 TIMEOUT 120)
endforeach()
