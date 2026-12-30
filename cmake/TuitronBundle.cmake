# tuitron_bundle(TARGET program NAME "Display Name" ID com.example.app [ICON file])
# Packages a program built in this project with `tuitron build`, into the build folder.
include_guard(GLOBAL)
function(tuitron_bundle)
  cmake_parse_arguments(B "" "TARGET;NAME;ID;ICON" "" ${ARGN})
  set(config "${CMAKE_BINARY_DIR}/tuitron/${B_TARGET}.toml")
  set(icon_line "")
  if(B_ICON)
    set(icon_line "icon = \"${B_ICON}\"\n")
  endif()
  file(GENERATE OUTPUT "${config}" CONTENT
"[app]
name = \"${B_NAME}\"
id = \"${B_ID}\"
version = \"${PROJECT_VERSION}\"
exec = \"$<TARGET_FILE:${B_TARGET}>\"
${icon_line}")
  add_custom_target(${B_TARGET}_app ALL
    COMMAND $<TARGET_FILE:tuitron_cli> build --config "${config}" --out "${CMAKE_BINARY_DIR}"
    DEPENDS tuitron_cli tuitron-host ${B_TARGET}
    COMMENT "Packaging ${B_NAME} with tuitron build"
    VERBATIM)
endfunction()
