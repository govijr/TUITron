# axtui-host: the window an app runs in.
set(sources main.cpp session.cpp renderer.cpp input.cpp selection.cpp direct.cpp updates.cpp shell_env.cpp agent.cpp mcp.cpp)
if(WIN32)
  list(APPEND sources pty_windows.cpp endpoint_windows.cpp)
else()
  list(APPEND sources pty_posix.cpp endpoint_posix.cpp)
endif()
if(APPLE)
  enable_language(OBJCXX)
  list(APPEND sources native_mac.mm native_api_mac.mm)
  set_source_files_properties(native_mac.mm native_api_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
elseif(WIN32)
  list(APPEND sources native_win.cpp)
else()
  list(APPEND sources native_other.cpp)
endif()

add_executable(axtui-host ${sources})
# wire.hpp, drawing mode's messages, is header-only and shared with the library.
target_include_directories(axtui-host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/include)
target_link_libraries(axtui-host PRIVATE axtui_config axtui_update ghostty-vt-static SDL3_ttf::SDL3_ttf SDL3::SDL3)
if(UNIX AND NOT APPLE)
  target_link_libraries(axtui-host PRIVATE util)  # forkpty
endif()
if(APPLE)
  target_link_libraries(axtui-host PRIVATE "-framework Cocoa" "-framework Carbon" "-framework CoreText" "-framework UserNotifications")
endif()
if(WIN32)
  # A window's program, not a console's: opened from Explorer it shouldn't bring up a console too.
  set_target_properties(axtui-host PROPERTIES WIN32_EXECUTABLE ON)
  if(MSVC)
    target_sources(axtui-host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../utf8.manifest)
  endif()
  target_link_libraries(axtui-host PRIVATE bcrypt comctl32 dwmapi ole32 shell32)
  # axtui build copies every DLL beside axtui-host into the app, so put SDL's there.
  add_custom_command(TARGET axtui-host POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:axtui-host> $<TARGET_FILE_DIR:axtui-host>
    COMMAND_EXPAND_LISTS)
endif()
if(MSVC)
  target_compile_options(axtui-host PRIVATE /W4)
else()
  target_compile_options(axtui-host PRIVATE -Wall -Wextra)
endif()
