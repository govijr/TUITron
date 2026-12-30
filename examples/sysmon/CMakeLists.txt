# sysmon: this Mac's CPU cycles, memory, network and processes. The main project includes this,
# and it can also be built by itself:
#
#   cmake -S examples/sysmon -B build-sysmon && cmake --build build-sysmon -j
#   ./build-sysmon/sysmon
cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(sysmon VERSION 0.1.0 LANGUAGES CXX)
  include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/TuitronDefaults.cmake)
  tuitron_library()
  enable_testing()
endif()

# Everything but main.cpp, which is the command itself, so the tests can use the rest.
# Only libproc, mach and sysctl are used, which come with macOS.
add_library(sysmon_core STATIC sample.cpp model.cpp live.cpp format.cpp chip.cpp dashboard.cpp detail.cpp wall.cpp
  bench.cpp bench_file.cpp bench_cli.cpp)
target_include_directories(sysmon_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(sysmon_core PUBLIC tuitron)
add_executable(sysmon main.cpp)
target_link_libraries(sysmon PRIVATE sysmon_core)
tuitron_defaults(sysmon_core sysmon)

if(BUILD_TESTING OR CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  add_executable(sysmon_test tests/sysmon_test.cpp)
  target_link_libraries(sysmon_test PRIVATE sysmon_core)
  add_test(NAME sysmon COMMAND sysmon_test)
  add_executable(sysmon_bench_test tests/bench_test.cpp)
  target_link_libraries(sysmon_bench_test PRIVATE sysmon_core)
  add_test(NAME sysmon_bench COMMAND sysmon_bench_test)
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(NAME sysmon_bench_cli COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/bench_cli_test.py
      $<TARGET_FILE:sysmon>)
  endif()
endif()
