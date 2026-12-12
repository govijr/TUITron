# Everything the library can draw. With AXTUI Desktop built, it's also packaged as "AXTUI Gallery.app".
add_executable(gallery main.cpp)
target_link_libraries(gallery PRIVATE axtui)
axtui_defaults(gallery)
if(COMMAND axtui_bundle AND TARGET axtui_cli)
  axtui_bundle(TARGET gallery NAME "AXTUI Gallery" ID dev.axtui.gallery)
endif()
