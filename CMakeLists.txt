cmake_minimum_required(VERSION 3.20)
project(axtui VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
option(AXTUI_HOST "Build axtui-host, which runs TUI programs as desktop apps (needs SDL3, SDL3_ttf and zig 0.17)" ON)
if(NOT APPLE)
  # The library only has a Core Text font backend so far (to port, implement font.hpp with FreeType).
  # The host is cross-platform, so build just that.
  if(AXTUI_HOST)
    message(STATUS "Not macOS: building only axtui-host")
    add_subdirectory(host)
    return()
  endif()
  message(FATAL_ERROR "Only the Core Text font backend exists so far. To port, implement font.hpp with FreeType.")
endif()
option(AXTUI_SANITIZE "Build with ASan and UBSan" OFF)
if(AXTUI_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()
find_package(ZLIB REQUIRED)

# The library. It knows nothing about ax.
add_library(axtui STATIC
  lib/axtui/text.cpp lib/axtui/canvas.cpp lib/axtui/font_coretext.cpp lib/axtui/node.cpp
  lib/axtui/input.cpp lib/axtui/terminal.cpp lib/axtui/presenter.cpp lib/axtui/loop.cpp
  lib/axtui/editor.cpp lib/axtui/png.cpp lib/axtui/log.cpp lib/axtui/image.cpp lib/axtui/image_apple.cpp
  lib/axtui/theme.cpp lib/axtui/markdown.cpp lib/axtui/face_coretext.cpp lib/axtui/flow.cpp lib/axtui/ui.cpp lib/axtui/widgets.cpp lib/axtui/test.cpp)
target_include_directories(axtui PUBLIC lib)
target_compile_options(axtui PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(axtui PUBLIC ZLIB::ZLIB
  "-framework CoreText" "-framework ImageIO" "-framework CoreGraphics" "-framework CoreFoundation")

# The prototype: GX's interface, driven by a scripted agent.
add_library(axui STATIC app/view.cpp app/logo.cpp app/demo.cpp)
target_include_directories(axui PUBLIC app)
target_compile_options(axui PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(axui PUBLIC axtui)
add_executable(gx-ui app/main.cpp)
target_compile_options(gx-ui PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(gx-ui PRIVATE axui)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  set_property(TARGET axtui axui gx-ui PROPERTY INTERPROCEDURAL_OPTIMIZATION ON)
  target_link_options(gx-ui PRIVATE -Wl,-dead_strip)
endif()

foreach(example hello gallery)
  add_executable(${example} examples/${example}.cpp)
  target_compile_options(${example} PRIVATE -Wall -Wextra -Wpedantic)
  target_link_libraries(${example} PRIVATE axtui)
  if(CMAKE_BUILD_TYPE STREQUAL "Release")
    set_property(TARGET ${example} PROPERTY INTERPROCEDURAL_OPTIMIZATION ON)
    target_link_options(${example} PRIVATE -Wl,-dead_strip -Wl,-dead_strip_dylibs)
  endif()
endforeach()

if(AXTUI_HOST)
  add_subdirectory(host)
  axtui_bundle(TARGET gallery NAME "AXTUI Gallery" ID dev.axtui.gallery)
endif()

enable_testing()
# Living Earth, which can also be built by itself: see its own file.
add_subdirectory(examples/globe)
# sysmon, the Mac monitor: see its own file.
if(EXISTS ${CMAKE_SOURCE_DIR}/examples/sysmon/CMakeLists.txt)
  add_subdirectory(examples/sysmon)
endif()
# mag, Markdown set as magazine pages.
add_subdirectory(examples/mag)
add_executable(axtui_tests tests/unit.cpp)
target_link_libraries(axtui_tests PRIVATE axui)
add_executable(keys_app tests/keys_app.cpp)
target_link_libraries(keys_app PRIVATE axtui)
add_test(NAME unit COMMAND axtui_tests)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME terminal COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/terminal_test.py $<TARGET_FILE:gx-ui>
    $<TARGET_FILE:hello> $<TARGET_FILE:keys_app> $<TARGET_FILE:globe>)
endif()
