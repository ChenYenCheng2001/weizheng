add_executable(wz-bench workloads.cpp gpu.cpp)
target_link_libraries(wz-bench PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
target_compile_options(wz-bench PRIVATE -O2 -fno-omit-frame-pointer)
