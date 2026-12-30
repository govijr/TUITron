# Settings shared by every part of TUItron. Included once by the top-level project, and by the parts that can be
# built on their own (desktop/, examples/globe, examples/sysmon).
include_guard(GLOBAL)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(TUITRON_SANITIZE "Build with ASan and UBSan" OFF)
if(TUITRON_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

# tuitron_defaults(target...): warnings for every target; for Release, link-time optimization, and for
# executables on macOS, dropping unused code and libraries.
function(tuitron_defaults)
  foreach(target IN LISTS ARGN)
    if(MSVC)
      target_compile_options(${target} PRIVATE /W4)
    else()
      target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
      set_property(TARGET ${target} PROPERTY INTERPROCEDURAL_OPTIMIZATION ON)
      get_target_property(type ${target} TYPE)
      if(APPLE AND type STREQUAL "EXECUTABLE")
        target_link_options(${target} PRIVATE -Wl,-dead_strip -Wl,-dead_strip_dylibs)
      endif()
    endif()
  endforeach()
endfunction()

# tuitron_library(): makes the tuitron target available to a part built on its own.
function(tuitron_library)
  if(NOT TARGET tuitron)
    add_subdirectory(${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../lib ${CMAKE_BINARY_DIR}/lib)
  endif()
endfunction()
