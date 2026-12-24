# Separate project, so that Google's sources one level up stay unchanged:
#   cmake -S parallel -B build/parallel && cmake --build build/parallel -j
cmake_minimum_required(VERSION 3.16)
project(ParallelSnappy LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Only the Snappy library. AGENTS.md shows how to run Google's own tests.
set(SNAPPY_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SNAPPY_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(SNAPPY_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/.." snappy EXCLUDE_FROM_ALL)

function(psnappy_warnings target)
  target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
endfunction()

# Everything that needs no MPI, so that unit tests can use it directly.
add_library(psnappy_core STATIC
  src/batch_source.cc
  src/batch_worker.cc
  src/crc32c.cc
  src/file_io.cc
  src/frame_index.cc
  src/framing.cc
  src/options.cc)
target_include_directories(psnappy_core PUBLIC src)
target_link_libraries(psnappy_core PUBLIC snappy)
psnappy_warnings(psnappy_core)

find_package(MPI REQUIRED COMPONENTS C)
add_executable(psnappy src/psnappy.cc)
target_link_libraries(psnappy PRIVATE psnappy_core MPI::MPI_C)
# Only the C interface is used; Open MPI 4 still ships the removed C++ one.
target_compile_definitions(psnappy PRIVATE OMPI_SKIP_MPICXX)
psnappy_warnings(psnappy)

option(PSNAPPY_BUILD_TESTS "Build the tests" ON)
if(NOT PSNAPPY_BUILD_TESTS)
  return()
endif()

enable_testing()

set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../third_party/googletest"
  googletest EXCLUDE_FROM_ALL)
include(GoogleTest)

add_executable(unit_tests
  tests/unit/batch_plan_test.cc
  tests/unit/batch_source_test.cc
  tests/unit/crc32c_test.cc
  tests/unit/decode_frame_test.cc
  tests/unit/file_errors_test.cc
  tests/unit/file_io_test.cc
  tests/unit/frame_index_test.cc
  tests/unit/frame_size_limit_test.cc
  tests/unit/frame_test.cc
  tests/unit/options_test.cc
  tests/unit/ordered_output_test.cc
  tests/unit/stream_header_test.cc)
target_link_libraries(unit_tests PRIVATE psnappy_core GTest::gtest_main)
psnappy_warnings(unit_tests)
gtest_discover_tests(unit_tests PROPERTIES LABELS unit)

# Frozen acceptance check from pull request 1.
add_executable(make_test_data tests/prototype/make_test_data.cc)
foreach(procs 1 2 3 4 8)
  add_test(NAME prototype_roundtrip_np${procs}
    COMMAND ${CMAKE_COMMAND}
      -DMPIEXEC=${MPIEXEC_EXECUTABLE}
      -DNUMPROC_FLAG=${MPIEXEC_NUMPROC_FLAG}
      -DPROCS=${procs}
      -DPSNAPPY=$<TARGET_FILE:psnappy>
      -DMAKE_TEST_DATA=$<TARGET_FILE:make_test_data>
      -DTESTDATA=${CMAKE_CURRENT_SOURCE_DIR}/../testdata
      -DWORK_DIR=${CMAKE_BINARY_DIR}/prototype_np${procs}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/prototype/check_roundtrip.cmake)
  set_tests_properties(prototype_roundtrip_np${procs} PROPERTIES
    LABELS prototype TIMEOUT 900)
endforeach()
