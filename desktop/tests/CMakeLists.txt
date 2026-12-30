# AXTUI Desktop's tests: the parts that don't need a window.
add_executable(axtui_host_selection_test selection_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../host/selection.cpp)
target_include_directories(axtui_host_selection_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../host)
target_link_libraries(axtui_host_selection_test PRIVATE ghostty-vt-static SDL3_ttf::SDL3_ttf SDL3::SDL3)
add_test(NAME host_selection COMMAND axtui_host_selection_test)

set(pty_source ${CMAKE_CURRENT_SOURCE_DIR}/../host/pty_posix.cpp)
if(WIN32)
  set(pty_source ${CMAKE_CURRENT_SOURCE_DIR}/../host/pty_windows.cpp)
endif()
add_executable(axtui_host_session_test session_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../host/session.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../host/selection.cpp ${pty_source})
target_include_directories(axtui_host_session_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../host)
target_link_libraries(axtui_host_session_test PRIVATE ghostty-vt-static SDL3_ttf::SDL3_ttf SDL3::SDL3)
if(UNIX AND NOT APPLE)
  target_link_libraries(axtui_host_session_test PRIVATE util)
endif()
add_test(NAME host_session COMMAND axtui_host_session_test)

# Drawing mode, both ends: needs the library for the program's side.
if(TARGET axtui AND NOT WIN32)
  add_executable(axtui_host_direct_test direct_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../host/direct.cpp)
  target_include_directories(axtui_host_direct_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../host)
  target_link_libraries(axtui_host_direct_test PRIVATE axtui::axtui)
  add_test(NAME host_direct COMMAND axtui_host_direct_test)
endif()

add_executable(axtui_sign_test sign_test.cpp)
target_link_libraries(axtui_sign_test PRIVATE axtui_update)
add_test(NAME update_sign COMMAND axtui_sign_test)

if(NOT WIN32)
  add_executable(axtui_update_test update_test.cpp)
  target_link_libraries(axtui_update_test PRIVATE axtui_update)
  add_test(NAME update_flow COMMAND axtui_update_test)
endif()

# The axtui command: what init writes, and the warnings build gives.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME cli COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli_test.py $<TARGET_FILE:axtui_cli>)
endif()

set(endpoint_source ${CMAKE_CURRENT_SOURCE_DIR}/../host/endpoint_posix.cpp)
if(WIN32)
  set(endpoint_source ${CMAKE_CURRENT_SOURCE_DIR}/../host/endpoint_windows.cpp)
endif()
add_executable(axtui_host_agent_test agent_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../host/agent.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../host/mcp.cpp ${endpoint_source})
target_include_directories(axtui_host_agent_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../host ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/include)
target_link_libraries(axtui_host_agent_test PRIVATE axtui_config)
add_test(NAME host_agent COMMAND axtui_host_agent_test)
if(Python3_FOUND)
  add_test(NAME native_clients COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/clients_test.py ${CMAKE_CURRENT_SOURCE_DIR}/../..)
  if(WIN32)
    # The real window, on the desktop: run with nobody using the mouse and keyboard.
    add_test(NAME windows_app COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/windows_app_test.py $<TARGET_FILE:axtui_cli> ${CMAKE_BINARY_DIR}/shots)
  endif()
endif()
