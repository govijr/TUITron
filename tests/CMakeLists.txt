# The library's own tests. Each example's tests live beside it.
add_executable(tuitron_tests unit.cpp)
target_link_libraries(tuitron_tests PRIVATE tuitron)
add_test(NAME unit COMMAND tuitron_tests)

# A small app that shows which keys are held, for the terminal test.
add_executable(keys_app apps/keys.cpp)
target_link_libraries(keys_app PRIVATE tuitron)

# Runs apps in a fake terminal that understands kitty graphics, and checks what it would show.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND AND TARGET hello)
  add_test(NAME terminal COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/terminal_test.py
    $<TARGET_FILE:hello> $<TARGET_FILE:keys_app>)
endif()
