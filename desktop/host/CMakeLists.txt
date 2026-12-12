# axtui-host: the window an app runs in.
set(sources main.cpp session.cpp renderer.cpp input.cpp shell_env.cpp)
if(WIN32)
  list(APPEND sources pty_windows.cpp)
else()
  list(APPEND sources pty_posix.cpp)
endif()

add_executable(axtui-host ${sources})
target_link_libraries(axtui-host PRIVATE axtui_config ghostty-vt-static SDL3_ttf::SDL3_ttf SDL3::SDL3)
if(UNIX AND NOT APPLE)
  target_link_libraries(axtui-host PRIVATE util)  # forkpty
endif()
if(WIN32)
  # axtui build copies every DLL beside axtui-host into the app, so put SDL's there. (Untested.)
  add_custom_command(TARGET axtui-host POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:axtui-host> $<TARGET_FILE_DIR:axtui-host>
    COMMAND_EXPAND_LISTS)
endif()
if(MSVC)
  target_compile_options(axtui-host PRIVATE /W4)
else()
  target_compile_options(axtui-host PRIVATE -Wall -Wextra)
endif()
