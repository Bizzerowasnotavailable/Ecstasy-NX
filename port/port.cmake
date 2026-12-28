# Ecstasy-NX's own part of the runner, included by ps22switch's CMakeLists.txt (PS2_PORT) once the target ps2run exists.
foreach(name port settings ui pages launcher menu)
    target_sources(ps2run PRIVATE "${CMAKE_CURRENT_LIST_DIR}/${name}.cpp")
endforeach()
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/ui.cpp" PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/font.dat")
