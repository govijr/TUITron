# Living Earth. The main project includes this, and it can also be built by itself:
#
#   cmake -S examples/globe -B build-globe && cmake --build build-globe -j
#   ./build-globe/globe
cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(globe VERSION 0.1.0 LANGUAGES CXX)
  include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/TuitronDefaults.cmake)
  tuitron_library()
  enable_testing()
endif()

# Only this example uses the network, so only it needs libcurl.
find_package(CURL REQUIRED)
add_library(globe_core STATIC earth.cpp quakes.cpp)
target_include_directories(globe_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(globe_core PUBLIC tuitron CURL::libcurl)
add_executable(globe main.cpp)
target_link_libraries(globe PRIVATE globe_core)
tuitron_defaults(globe_core globe)

if(BUILD_TESTING OR CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  add_executable(globe_test tests/globe_test.cpp)
  target_link_libraries(globe_test PRIVATE globe_core)
  add_test(NAME globe COMMAND globe_test)
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_FOUND)
    add_test(NAME globe_feed COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/globe_feed_test.py
      $<TARGET_FILE:globe_test>)
  endif()
endif()
