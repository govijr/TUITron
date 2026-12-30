# Everything the library can draw. With TUItron Desktop built, it's also packaged as "TUItron Gallery.app".
add_executable(gallery main.cpp)
target_link_libraries(gallery PRIVATE tuitron)
tuitron_defaults(gallery)
if(COMMAND tuitron_bundle AND TARGET tuitron_cli)
  tuitron_bundle(TARGET gallery NAME "TUItron Gallery" ID dev.tuitron.gallery)
endif()
