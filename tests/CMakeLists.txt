if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_test(NAME native_smoke COMMAND Python3::Interpreter
           ${CMAKE_CURRENT_SOURCE_DIR}/native_smoke.py $<TARGET_FILE:wz>)
  set_tests_properties(native_smoke PROPERTIES TIMEOUT 60)
  return()
endif()

add_executable(wz_tests test_core.cpp)
target_link_libraries(wz_tests PRIVATE wz_core wz_warnings)
add_test(NAME core COMMAND wz_tests)

add_test(NAME cli_version COMMAND wz --version)
set_tests_properties(cli_version PROPERTIES PASS_REGULAR_EXPRESSION "^wz ${PROJECT_VERSION} ")

add_test(NAME mcp_stdio COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/mcp_smoke.sh $<TARGET_FILE:wz>)
add_test(NAME run_smoke COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/run_smoke.sh $<TARGET_FILE:wz>)

# Validation against workloads with known ground truth (exit 77 = skipped: capability absent).
foreach(case cpu mem io spawn hot alloc gpu blindspots)
  add_test(NAME validation.${case}
           COMMAND bash ${PROJECT_SOURCE_DIR}/validation/fidelity.sh ${case} $<TARGET_FILE:wz> $<TARGET_FILE:wz-bench>)
  set_tests_properties(validation.${case} PROPERTIES LABELS validation SKIP_RETURN_CODE 77 TIMEOUT 120)
endforeach()
