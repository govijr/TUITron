# Apps made with the library. Each folder is one app, with its tests beside it.
add_subdirectory(hello)
add_subdirectory(gallery)
add_subdirectory(globe)    # Living Earth: day and night, and live earthquakes (libcurl)
if(APPLE)  # reads libproc, mach and sysctl
  add_subdirectory(sysmon)   # this Mac's CPU, memory, network and processes, and a benchmark tool
endif()
add_subdirectory(mag)      # Markdown set as magazine pages
