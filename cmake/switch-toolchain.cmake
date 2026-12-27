# devkitPro's Switch toolchain, usable from any CMake.
#
# devkitPro's own file refuses to load in a CMake that was not started from msys2 on Windows. Its compiler and tools are ordinary
# Windows programs, so the only thing in the way is that check: it reads CMAKE_HOST_WIN32, which is hidden from it here and put back.
cmake_minimum_required(VERSION 3.20)

if(NOT DEFINED ENV{DEVKITPRO} OR "$ENV{DEVKITPRO}" STREQUAL "")
    message(FATAL_ERROR "DEVKITPRO is not set: point it at the devkitPro folder (for example C:/devkitPro or /opt/devkitpro)")
endif()
if(NOT EXISTS "$ENV{DEVKITPRO}/cmake/Switch.cmake")
    message(FATAL_ERROR "$ENV{DEVKITPRO}/cmake/Switch.cmake not found: install devkitPro's switch-dev package group")
endif()

set(_ecstasy_host_win32 "${CMAKE_HOST_WIN32}")
set(CMAKE_HOST_WIN32 "")
include("$ENV{DEVKITPRO}/cmake/Switch.cmake")
set(CMAKE_HOST_WIN32 "${_ecstasy_host_win32}")
unset(_ecstasy_host_win32)
