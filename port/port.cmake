# Ecstasy-NX's own part of the runner, included by ps22switch's CMakeLists.txt (PS2_PORT) once the target ps2run exists.
foreach(name port settings ui pages launcher menu mods download script lua)
    target_sources(ps2run PRIVATE "${CMAKE_CURRENT_LIST_DIR}/${name}.cpp")
endforeach()
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/ui.cpp" PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/font.dat")
target_include_directories(ps2run PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../toolchain/lua/lua-5.4.8/src")  # `ecstasy setup` fetches it
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/lua.cpp" PROPERTIES COMPILE_OPTIONS "-w")
if(NINTENDO_SWITCH)
    find_library(PORT_CURL curl REQUIRED)  # devkitPro's switch-curl
    target_link_libraries(ps2run PRIVATE "${PORT_CURL}" z)
endif()
