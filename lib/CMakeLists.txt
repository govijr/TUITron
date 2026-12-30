# libtuitron: terminal apps drawn with real pixels, through the kitty graphics protocol.
#
# Text is drawn with Core Text on macOS, and with FreeType, HarfBuzz and Fontconfig elsewhere; pictures are read with
# ImageIO on macOS and stb_image elsewhere. TUITRON_TEXT=freetype uses the portable ones on macOS too, to try them.
find_package(ZLIB REQUIRED)

if(APPLE)
  set(tuitron_text_default coretext)
else()
  set(tuitron_text_default freetype)
endif()
set(TUITRON_TEXT ${tuitron_text_default} CACHE STRING "How libtuitron draws text and reads pictures: coretext (macOS) or freetype")
set_property(CACHE TUITRON_TEXT PROPERTY STRINGS coretext freetype)

add_library(tuitron STATIC
  src/canvas.cpp src/direct.cpp src/editor.cpp src/flow.cpp src/image.cpp src/input.cpp src/log.cpp src/loop.cpp
  src/markdown.cpp src/node.cpp src/png.cpp src/presenter.cpp src/terminal.cpp src/test.cpp src/text.cpp src/theme.cpp
  src/ui.cpp src/widgets.cpp)
add_library(tuitron::tuitron ALIAS tuitron)
target_include_directories(tuitron PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_compile_features(tuitron PUBLIC cxx_std_20)
target_link_libraries(tuitron PUBLIC ZLIB::ZLIB)

if(TUITRON_TEXT STREQUAL "coretext")
  if(NOT APPLE)
    message(FATAL_ERROR "TUITRON_TEXT=coretext needs macOS. Use TUITRON_TEXT=freetype.")
  endif()
  target_sources(tuitron PRIVATE src/face_coretext.cpp src/font_coretext.cpp src/image_apple.cpp)
  target_link_libraries(tuitron PUBLIC
    "-framework CoreText" "-framework ImageIO" "-framework CoreGraphics" "-framework CoreFoundation")
elseif(TUITRON_TEXT STREQUAL "freetype")
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(TUITRON_FONTS REQUIRED IMPORTED_TARGET freetype2 harfbuzz fontconfig)
  include(FetchContent)
  FetchContent_Declare(stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7)  # stb has no releases, so a commit is pinned
  FetchContent_MakeAvailable(stb)
  target_sources(tuitron PRIVATE src/ft.cpp src/face_freetype.cpp src/font_freetype.cpp src/image_stb.cpp)
  target_include_directories(tuitron SYSTEM PRIVATE ${stb_SOURCE_DIR})
  target_link_libraries(tuitron PRIVATE PkgConfig::TUITRON_FONTS)
else()
  message(FATAL_ERROR "TUITRON_TEXT must be coretext or freetype, not ${TUITRON_TEXT}.")
endif()
tuitron_defaults(tuitron)
