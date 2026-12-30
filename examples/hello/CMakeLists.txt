# The smallest app.
add_executable(hello main.cpp)
target_link_libraries(hello PRIVATE tuitron)
tuitron_defaults(hello)
