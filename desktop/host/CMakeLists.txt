# tuitron-host: the window an app runs in.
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

add_executable(tuitron-host ${sources})
# wire.hpp, drawing mode's messages, is header-only and shared with the library.
target_include_directories(tuitron-host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/include)
target_link_libraries(tuitron-host PRIVATE tuitron_config tuitron_update ghostty-vt-static SDL3_ttf::SDL3_ttf SDL3::SDL3)
if(UNIX AND NOT APPLE)
  target_link_libraries(tuitron-host PRIVATE util)  # forkpty
endif()
if(APPLE)
  target_link_libraries(tuitron-host PRIVATE "-framework Cocoa" "-framework Carbon" "-framework CoreText" "-framework UserNotifications")
endif()
if(WIN32)
  # A window's program, not a console's: opened from Explorer it shouldn't bring up a console too.
  set_target_properties(tuitron-host PROPERTIES WIN32_EXECUTABLE ON)
  if(MSVC)
    target_sources(tuitron-host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../utf8.manifest)
  endif()
  target_link_libraries(tuitron-host PRIVATE bcrypt comctl32 dwmapi ole32 shell32)
  # tuitron build copies every DLL beside tuitron-host into the app, so put SDL's there.
  add_custom_command(TARGET tuitron-host POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:tuitron-host> $<TARGET_FILE_DIR:tuitron-host>
    COMMAND_EXPAND_LISTS)
  if(MSVC)
    # And the compiler's own libraries, which a clean Windows doesn't have.
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
    set(CMAKE_INSTALL_UCRT_LIBRARIES FALSE)  # part of Windows 10
    include(InstallRequiredSystemLibraries)
    set(runtime ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS})
    list(FILTER runtime INCLUDE REGEX "/(msvcp140|vcruntime140|vcruntime140_1)\\.dll$")
    list(LENGTH runtime found)
    if(NOT found EQUAL 3)
      message(FATAL_ERROR "The Visual C++ runtime wasn't found (${runtime}); apps wouldn't start without it")
    endif()
    add_custom_command(TARGET tuitron-host POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${runtime} $<TARGET_FILE_DIR:tuitron-host>)
  endif()
endif()
if(MSVC)
  target_compile_options(tuitron-host PRIVATE /W4)
else()
  target_compile_options(tuitron-host PRIVATE -Wall -Wextra)
endif()
