# sysmon: this Mac's CPU cycles, memory, network and processes. The main project includes this,
# and it can also be built by itself:
#
#   cmake -S examples/sysmon -B build-sysmon && cmake --build build-sysmon -j
#   ./build-sysmon/sysmon
cmake_minimum_required(VERSION 3.20)
if(NOT TARGET axtui)
  project(sysmon VERSION 0.1.0 LANGUAGES CXX)
  set(CMAKE_CXX_STANDARD 20)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_CXX_EXTENSIONS OFF)
  if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
  endif()
  option(AXTUI_SANITIZE "Build with ASan and UBSan" OFF)
  if(AXTUI_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
  endif()
  find_package(ZLIB REQUIRED)
  set(lib ${CMAKE_CURRENT_SOURCE_DIR}/../../lib)
  file(GLOB sources CONFIGURE_DEPENDS ${lib}/axtui/*.cpp)
  add_library(axtui STATIC ${sources})
  target_include_directories(axtui PUBLIC ${lib})
  target_compile_options(axtui PRIVATE -Wall -Wextra -Wpedantic)
  target_link_libraries(axtui PUBLIC ZLIB::ZLIB "-framework CoreText" "-framework ImageIO"
    "-framework CoreGraphics" "-framework CoreFoundation")
  enable_testing()
endif()

# Everything but main.cpp, which is the command itself, so the tests can use the rest.
# Only libproc, mach and sysctl are used, which come with macOS.
set(tests ${CMAKE_CURRENT_SOURCE_DIR}/../../tests)
add_library(sysmon_core STATIC sample.cpp model.cpp live.cpp format.cpp chip.cpp dashboard.cpp detail.cpp wall.cpp bench.cpp bench_file.cpp bench_cli.cpp)
target_include_directories(sysmon_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(sysmon_core PUBLIC axtui)
add_executable(sysmon main.cpp)
target_link_libraries(sysmon PRIVATE sysmon_core)
foreach(target sysmon_core sysmon)
  target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
endforeach()
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  set_property(TARGET sysmon_core sysmon PROPERTY INTERPROCEDURAL_OPTIMIZATION ON)
  target_link_options(sysmon PRIVATE -Wl,-dead_strip -Wl,-dead_strip_dylibs)
endif()

add_executable(sysmon_test ${tests}/sysmon_test.cpp)
target_link_libraries(sysmon_test PRIVATE sysmon_core)
add_test(NAME sysmon COMMAND sysmon_test)

add_executable(sysmon_bench_test ${tests}/bench_test.cpp)
target_link_libraries(sysmon_bench_test PRIVATE sysmon_core)
add_test(NAME sysmon_bench COMMAND sysmon_bench_test)
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
  add_test(NAME sysmon_bench_cli COMMAND ${Python3_EXECUTABLE} ${tests}/bench_cli_test.py $<TARGET_FILE:sysmon>)
endif()
