# axtui-host: runs any terminal UI program in a desktop window.
# Cross-platform: SDL3 for windows and input, SDL3_ttf for glyphs, libghostty-vt as the terminal.
# Builds by itself (cmake -S host -B build-host) or from the top-level project.
cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(axtui_host VERSION 0.1.0 LANGUAGES C CXX)
  set(CMAKE_CXX_STANDARD 20)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
  endif()
else()
  enable_language(C)
endif()

find_package(SDL3 REQUIRED CONFIG)
find_package(SDL3_ttf REQUIRED CONFIG)

# libghostty-vt, pinned to a release. Its CMake wrapper runs zig (0.17.x) to build it.
# A local checkout in third_party/ghostty is used if present; otherwise it's downloaded.
include(FetchContent)
set(AXTUI_GHOSTTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/ghostty")
if(EXISTS "${AXTUI_GHOSTTY_DIR}/CMakeLists.txt" AND NOT DEFINED FETCHCONTENT_SOURCE_DIR_GHOSTTY)
  set(FETCHCONTENT_SOURCE_DIR_GHOSTTY "${AXTUI_GHOSTTY_DIR}")
endif()
FetchContent_Declare(ghostty
  GIT_REPOSITORY https://github.com/ghostty-org/ghostty.git
  GIT_TAG vt-1.1.0
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(ghostty)

# toml++ reads axtui.toml (header-only, MIT).
FetchContent_Declare(tomlplusplus
  GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
  GIT_TAG v3.4.0
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(tomlplusplus)

# What the host and the CLI share: reading axtui.toml.
add_library(axtui_config STATIC config.cpp)
target_compile_features(axtui_config PUBLIC cxx_std_20)
target_link_libraries(axtui_config PUBLIC tomlplusplus::tomlplusplus)

set(AXTUI_HOST_SOURCES main.cpp session.cpp renderer.cpp input.cpp shell_env.cpp)
if(WIN32)
  list(APPEND AXTUI_HOST_SOURCES pty_windows.cpp)
else()
  list(APPEND AXTUI_HOST_SOURCES pty_posix.cpp)
endif()

if(MSVC)
  set(AXTUI_WARNINGS /W4)
else()
  set(AXTUI_WARNINGS -Wall -Wextra)
endif()

add_executable(axtui-host ${AXTUI_HOST_SOURCES})
target_compile_options(axtui-host PRIVATE ${AXTUI_WARNINGS})
target_link_libraries(axtui-host PRIVATE axtui_config ghostty-vt-static SDL3_ttf::SDL3_ttf SDL3::SDL3)
if(UNIX AND NOT APPLE)
  target_link_libraries(axtui-host PRIVATE util)  # forkpty
endif()

# The CLI. It finds axtui-host next to itself, so both are built into the same folder.
# (The target is axtui_cli because the library is already called axtui; the program is axtui.)
add_executable(axtui_cli cli.cpp)
set_target_properties(axtui_cli PROPERTIES OUTPUT_NAME axtui)
target_compile_options(axtui_cli PRIVATE ${AXTUI_WARNINGS})
target_link_libraries(axtui_cli PRIVATE axtui_config)
add_dependencies(axtui_cli axtui-host)

# axtui_bundle(TARGET program NAME "Display Name" ID com.example.app [ICON file])
# Packages a program built in this project with `axtui build`, into the build folder.
function(axtui_bundle)
  cmake_parse_arguments(B "" "TARGET;NAME;ID;ICON" "" ${ARGN})
  set(config "${CMAKE_BINARY_DIR}/axtui/${B_TARGET}.toml")
  set(icon_line "")
  if(B_ICON)
    set(icon_line "icon = \"${B_ICON}\"\n")
  endif()
  file(GENERATE OUTPUT "${config}" CONTENT
"[app]
name = \"${B_NAME}\"
id = \"${B_ID}\"
version = \"${PROJECT_VERSION}\"
exec = \"$<TARGET_FILE:${B_TARGET}>\"
${icon_line}")
  add_custom_target(${B_TARGET}_app ALL
    COMMAND $<TARGET_FILE:axtui_cli> build --config "${config}" --out "${CMAKE_BINARY_DIR}"
    DEPENDS axtui_cli axtui-host ${B_TARGET}
    COMMENT "Packaging ${B_NAME} with axtui build"
    VERBATIM)
endfunction()
