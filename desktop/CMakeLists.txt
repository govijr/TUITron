# TUItron Desktop: runs any terminal UI program as a desktop app.
#   config/  reading tuitron.toml, shared by the host and the CLI
#   update/  signed updates: making them (CLI) and installing them (host)
#   host/    tuitron-host, the window: SDL3 for windows and input, SDL3_ttf for glyphs, libghostty-vt as the terminal
#   cli/     tuitron, which makes, runs, builds, packages and notarizes apps
# Cross-platform. Builds by itself (cmake -S desktop -B build-desktop) or from the top-level project.
cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(tuitron_desktop VERSION 0.2.0 LANGUAGES C CXX)
  include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/TuitronDefaults.cmake)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
else()
  enable_language(C)
endif()

# The version tuitron --version prints, from project(): a release tag must match it.
add_compile_definitions(TUITRON_VERSION="${PROJECT_VERSION}")
if(MSVC)
  add_compile_options(/utf-8)  # text in the source is UTF-8, and stays so in the program
endif()
if(WIN32)
  add_compile_definitions(NOMINMAX)  # windows.h's min and max macros break std::min and std::max
endif()

find_package(SDL3 REQUIRED CONFIG)
find_package(SDL3_ttf REQUIRED CONFIG)

# libghostty-vt, pinned to a release. Its CMake wrapper runs zig (0.17.x) to build it.
# A local checkout in third_party/ghostty is used if present; otherwise it's downloaded.
include(FetchContent)
set(TUITRON_GHOSTTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/ghostty")
if(EXISTS "${TUITRON_GHOSTTY_DIR}/CMakeLists.txt" AND NOT DEFINED FETCHCONTENT_SOURCE_DIR_GHOSTTY)
  set(FETCHCONTENT_SOURCE_DIR_GHOSTTY "${TUITRON_GHOSTTY_DIR}")
endif()
# Zig compiles for the very processor it runs on unless told otherwise, and what's built here goes into apps for other
# people's computers. (-Dtarget, which the macOS releases pass, means any processor too.)
if(NOT GHOSTTY_ZIG_BUILD_FLAGS MATCHES "-D(cpu|target)=")
  set(GHOSTTY_ZIG_BUILD_FLAGS "${GHOSTTY_ZIG_BUILD_FLAGS};-Dcpu=baseline" CACHE STRING "Additional flags to pass to zig build" FORCE)
endif()
FetchContent_Declare(ghostty
  GIT_REPOSITORY https://github.com/ghostty-org/ghostty.git
  GIT_TAG vt-1.1.0
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(ghostty)

# toml++ reads tuitron.toml (header-only, MIT).
FetchContent_Declare(tomlplusplus
  GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
  GIT_TAG v3.4.0
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(tomlplusplus)

add_subdirectory(update)
add_subdirectory(config)
add_subdirectory(host)
add_subdirectory(cli)
if(BUILD_TESTING OR CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  enable_testing()
  add_subdirectory(tests)
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/TuitronBundle.cmake)
