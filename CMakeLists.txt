# borderlands - ReXGlue Recompiled Project
#
# SDK boilerplate lives in generated/rexglue.cmake.

cmake_minimum_required(VERSION 3.25)
project(borderlands LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(generated/rexglue.cmake)

# Sources
set(BORDERLANDS_SOURCES
    src/main.cpp
    src/xam_input_lock.cpp
    src/crash_dump.cpp
    src/xam_content_guard.cpp
)

if(WIN32)
    add_executable(borderlands WIN32 ${BORDERLANDS_SOURCES})
else()
    add_executable(borderlands ${BORDERLANDS_SOURCES})
endif()

rexglue_setup_target(borderlands GPU_PLUGINS xenos)
