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
    src/borderlands_cvars.cpp
    src/hook_registry.cpp
    src/xam_input_lock.cpp
    src/crash_dump.cpp
    src/xam_content_guard.cpp
    src/movies_empty_basename_guard.cpp
    src/movies_intro_skip.cpp
    src/load_fail_probe.cpp
    src/engine_state_probe.cpp
    src/xam_dirtydisc_stub.cpp
    src/xam_loader_stub.cpp
    src/xam_media_stub.cpp
    src/xam_voice_micarray.cpp
    src/xam_device_stub.cpp
    src/xam_mount_shadow.cpp
    src/xex_privilege_guard.cpp
    src/thread_affinity.cpp
)

if(WIN32)
    add_executable(borderlands WIN32 ${BORDERLANDS_SOURCES})
else()
    add_executable(borderlands ${BORDERLANDS_SOURCES})
endif()

rexglue_setup_target(borderlands GPU_PLUGINS xenos)
