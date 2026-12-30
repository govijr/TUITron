# Built-in updates (docs/updates.md): Ed25519 signatures, the feed, and fetching and installing
# a new version. Shared by the host (which installs updates) and the CLI (which makes them).
find_package(CURL REQUIRED)
add_library(axtui_update STATIC sign.cpp feed.cpp updater.cpp)
if(WIN32)
  target_sources(axtui_update PRIVATE updater_windows.cpp)
endif()
target_include_directories(axtui_update PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
  # wire.hpp, the JSON reader and writer, is header-only and shared with the library.
  ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/include)
target_compile_features(axtui_update PUBLIC cxx_std_20)
target_link_libraries(axtui_update PUBLIC CURL::libcurl)
if(APPLE)
  target_link_libraries(axtui_update PUBLIC "-framework Security")
elseif(WIN32)
  target_link_libraries(axtui_update PUBLIC bcrypt)
endif()
if(MSVC)
  target_compile_options(axtui_update PRIVATE /W4)
else()
  target_compile_options(axtui_update PRIVATE -Wall -Wextra)
endif()
