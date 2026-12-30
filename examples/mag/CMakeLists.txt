# mag: Markdown set as magazine pages.
add_library(mag_core STATIC article.cpp sample.cpp magazine.cpp)
target_include_directories(mag_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(mag_core PUBLIC tuitron)
add_executable(mag main.cpp)
target_link_libraries(mag PRIVATE mag_core)
tuitron_defaults(mag_core mag)

if(BUILD_TESTING)
  add_executable(mag_test tests/mag_test.cpp)
  target_link_libraries(mag_test PRIVATE mag_core)
  add_test(NAME mag COMMAND mag_test)
endif()
