# axtui, the command. It finds axtui-host next to itself, so both are built into the same folder (bin/).
# The target is axtui_cli because the library is already called axtui; the program is axtui.
add_library(axtui_package STATIC package.cpp)
target_include_directories(axtui_package PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(axtui_package PUBLIC axtui_config axtui_update)

add_executable(axtui_cli cli.cpp)
set_target_properties(axtui_cli PROPERTIES OUTPUT_NAME axtui)
target_link_libraries(axtui_cli PRIVATE axtui_package)
add_dependencies(axtui_cli axtui-host)
foreach(target axtui_package axtui_cli)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endforeach()

# axtui-dist: makes the release folders (bin/ and lib/) that .github/workflows/release.yml uploads.
add_executable(axtui_dist dist.cpp)
set_target_properties(axtui_dist PROPERTIES OUTPUT_NAME axtui-dist)
target_link_libraries(axtui_dist PRIVATE axtui_package)
if(MSVC)
  target_compile_options(axtui_dist PRIVATE /W4)
else()
  target_compile_options(axtui_dist PRIVATE -Wall -Wextra)
endif()
