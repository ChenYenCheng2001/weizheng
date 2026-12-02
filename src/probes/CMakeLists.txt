# Probes are built independently of the wz core: they are injected into the target,
# never linked into wz. Usable standalone: cmake -S src/probes -B build-probes
cmake_minimum_required(VERSION 3.24)
if(NOT PROJECT_NAME)
  project(wz_probes LANGUAGES C CXX)
  set(CMAKE_CXX_STANDARD 20)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
endif()

find_package(Threads REQUIRED)

# Heap probe: no libstdc++ runtime, so it can be preloaded into any dynamic glibc program.
if(NOT WIN32)
  add_library(wz_alloc SHARED allocator.cpp)
  target_compile_options(wz_alloc PRIVATE -fno-exceptions -fno-rtti -fno-threadsafe-statics -O2)
  set_target_properties(wz_alloc PROPERTIES LINKER_LANGUAGE C)
  target_link_libraries(wz_alloc PRIVATE Threads::Threads)
  install(TARGETS wz_alloc LIBRARY DESTINATION lib/wz)
endif()

# CUDA probe: only when CUPTI headers and library are found (CUDA toolkit, or WZ_CUPTI_ROOT/WZ_CUDA_ROOT).
set(WZ_CUPTI_ROOT "" CACHE PATH "Directory with include/cupti.h and lib/libcupti.so*")
set(WZ_CUDA_ROOT "" CACHE STRING "Directories (;-list) whose include/ hold cuda.h and crt/host_defines.h")
set(_cuda_hints $ENV{CUDA_HOME}/include /usr/local/cuda/include)
foreach(r IN LISTS WZ_CUDA_ROOT)
  list(PREPEND _cuda_hints ${r}/include)
endforeach()
find_path(WZ_CUPTI_INCLUDE cupti.h HINTS ${WZ_CUPTI_ROOT}/include $ENV{CUDA_HOME}/extras/CUPTI/include
          /usr/local/cuda/extras/CUPTI/include /usr/local/cuda/include)
find_path(WZ_CUDA_INCLUDE cuda.h HINTS ${_cuda_hints})
find_path(WZ_CRT_INCLUDE crt/host_defines.h HINTS ${_cuda_hints})
if(WIN32)
  # Heap probe: hooks the heap functions of ntdll with Detours; wz adds it to the program's imports.
  set(_detours ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/detours)
  add_library(wz_heap SHARED heap_windows.cpp heap_windows.def ${_detours}/creatwth.cpp ${_detours}/detours.cpp
              ${_detours}/disasm.cpp ${_detours}/image.cpp ${_detours}/modules.cpp)
  target_include_directories(wz_heap SYSTEM PRIVATE ${_detours})
  set_target_properties(wz_heap PROPERTIES PREFIX "")
  if(MSVC)
    set_property(TARGET wz_heap PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
  else()
    target_link_options(wz_heap PRIVATE -static)
  endif()
  install(TARGETS wz_heap RUNTIME DESTINATION lib/wz LIBRARY DESTINATION lib/wz)

  # Windows: CUPTI is loaded at run time from the user's CUDA toolkit (or WZ_CUPTI_DLL), so headers are enough.
  if(WZ_CUPTI_INCLUDE AND WZ_CUDA_INCLUDE AND WZ_CRT_INCLUDE)
    add_library(wz_cuda SHARED cuda.cpp)
    target_include_directories(wz_cuda SYSTEM PRIVATE ${WZ_CUPTI_INCLUDE} ${WZ_CUDA_INCLUDE} ${WZ_CRT_INCLUDE})
    set_target_properties(wz_cuda PROPERTIES PREFIX "")
    if(MSVC)
      set_property(TARGET wz_cuda PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
    else()
      target_link_options(wz_cuda PRIVATE -static)
      target_compile_options(wz_cuda PRIVATE "-D__pragma(x)=_Pragma(#x)")  # CUDA headers use MSVC's __pragma
    endif()
    install(TARGETS wz_cuda RUNTIME DESTINATION lib/wz LIBRARY DESTINATION lib/wz)
    message(STATUS "wz: CUDA probe ON (CUPTI loaded at run time)")
  else()
    message(STATUS "wz: CUDA probe OFF (CUPTI headers not found; set WZ_CUPTI_ROOT/WZ_CUDA_ROOT)")
  endif()
  return()
endif()
find_library(WZ_CUPTI_LIB NAMES cupti libcupti.so.13 libcupti.so.12 libcupti.so.11
             HINTS ${WZ_CUPTI_ROOT}/lib ${WZ_CUPTI_ROOT}/lib64 $ENV{CUDA_HOME}/extras/CUPTI/lib64
             /usr/local/cuda/extras/CUPTI/lib64 /usr/local/cuda/lib64)
if(WZ_CUPTI_INCLUDE AND WZ_CUDA_INCLUDE AND WZ_CRT_INCLUDE AND WZ_CUPTI_LIB)
  add_library(wz_cuda SHARED cuda.cpp)
  target_include_directories(wz_cuda SYSTEM PRIVATE ${WZ_CUPTI_INCLUDE} ${WZ_CUDA_INCLUDE} ${WZ_CRT_INCLUDE})
  target_link_libraries(wz_cuda PRIVATE ${WZ_CUPTI_LIB})
  get_filename_component(_cupti_dir ${WZ_CUPTI_LIB} DIRECTORY)
  set_target_properties(wz_cuda PROPERTIES CXX_VISIBILITY_PRESET hidden BUILD_RPATH ${_cupti_dir}
                                           INSTALL_RPATH ${_cupti_dir})
  install(TARGETS wz_cuda LIBRARY DESTINATION lib/wz)
  message(STATUS "wz: CUDA probe ON (${WZ_CUPTI_LIB})")
else()
  message(STATUS "wz: CUDA probe OFF (CUPTI not found; set WZ_CUPTI_ROOT/WZ_CUDA_ROOT)")
endif()
