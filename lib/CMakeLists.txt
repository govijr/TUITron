# libaxtui: terminal apps drawn with real pixels, through the kitty graphics protocol.
# macOS only for now: text is drawn with Core Text (to port, implement font.hpp and face.hpp with FreeType).
find_package(ZLIB REQUIRED)

add_library(axtui STATIC
  src/canvas.cpp src/direct.cpp src/editor.cpp src/face_coretext.cpp src/flow.cpp src/font_coretext.cpp src/image.cpp
  src/image_apple.cpp src/input.cpp src/log.cpp src/loop.cpp src/markdown.cpp src/node.cpp src/png.cpp
  src/presenter.cpp src/terminal.cpp src/test.cpp src/text.cpp src/theme.cpp src/ui.cpp src/widgets.cpp)
add_library(axtui::axtui ALIAS axtui)
target_include_directories(axtui PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_compile_features(axtui PUBLIC cxx_std_20)
target_link_libraries(axtui PUBLIC ZLIB::ZLIB
  "-framework CoreText" "-framework ImageIO" "-framework CoreGraphics" "-framework CoreFoundation")
axtui_defaults(axtui)
