# Ecstasy-NX's own part of the runner, included by ps22switch's CMakeLists.txt (PS2_PORT) once the target ps2run exists.
foreach(name port settings ui pages launcher menu mods download script lua)
    target_sources(ps2run PRIVATE "${CMAKE_CURRENT_LIST_DIR}/${name}.cpp")
endforeach()
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/ui.cpp" PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/font.dat")
target_include_directories(ps2run PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../toolchain/lua/lua-5.4.8/src")  # `ecstasy setup` fetches it
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/lua.cpp" PROPERTIES COMPILE_OPTIONS "-w")
if(NINTENDO_SWITCH)
    foreach(name mbedtls mbedx509 mbedcrypto)  # devkitPro's switch-mbedtls
        find_library(PORT_${name} ${name} REQUIRED)
        target_link_libraries(ps2run PRIVATE "${PORT_${name}}")
    endforeach()
    find_path(PORT_MBEDTLS_INCLUDE mbedtls/ssl.h REQUIRED)
    target_include_directories(ps2run SYSTEM PRIVATE "${PORT_MBEDTLS_INCLUDE}")
    set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/download.cpp" PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/roots.pem")
endif()
