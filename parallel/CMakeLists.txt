# Parallel Snappy: MPI compression and decompression of one file.
#
# This is a separate CMake project so that Google's sources one level up stay
# unmodified. Configure this directory, not the repository root:
#   cmake -S parallel -B build && cmake --build build
cmake_minimum_required(VERSION 3.10)
project(ParallelSnappy LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(MPI REQUIRED COMPONENTS CXX)

# Build only the Snappy library: its tests need submodules we do not use.
set(SNAPPY_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SNAPPY_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(SNAPPY_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/.." snappy)

add_executable(psnappy psnappy.cc framing.cc)
target_link_libraries(psnappy PRIVATE snappy MPI::MPI_CXX)

add_executable(make_test_data make_test_data.cc)

foreach(target psnappy make_test_data)
  set_target_properties(${target} PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
  if(NOT MSVC)
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endforeach()

enable_testing()
foreach(procs 1 2 3 4 8)
  add_test(NAME roundtrip_np${procs}
    COMMAND ${CMAKE_COMMAND}
      -DMPIEXEC=${MPIEXEC_EXECUTABLE}
      -DNUMPROC_FLAG=${MPIEXEC_NUMPROC_FLAG}
      -DPROCS=${procs}
      -DPSNAPPY=$<TARGET_FILE:psnappy>
      -DMAKE_TEST_DATA=$<TARGET_FILE:make_test_data>
      -DTESTDATA=${CMAKE_CURRENT_SOURCE_DIR}/../testdata
      -DWORK_DIR=${CMAKE_BINARY_DIR}/roundtrip_np${procs}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/check_roundtrip.cmake)
endforeach()
