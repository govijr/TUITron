# The smallest app.
add_executable(hello main.cpp)
target_link_libraries(hello PRIVATE axtui)
axtui_defaults(hello)
