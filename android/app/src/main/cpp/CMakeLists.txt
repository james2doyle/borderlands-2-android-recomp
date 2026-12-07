# Borderlands - Android arm64 build.
#
# Builds the ReXGlue runtime, the Xenos GPU plugin, SDL3 and the recompiled game
# into `libmain.so`. Generated sources must already exist in generated/default
# (run `android/codegen_goty.sh` on the host first; rexglue is a host tool and
# cannot be built for Android).
#
# Usage (android/build_apk.sh does this):
#   cmake -S android/app/src/main/cpp -B build/android/game -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
#     -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 \
#     -DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Release \
#     -DREXSDK_DIR=<Android-patched rexglue-sdk 0.10.0 tree>

cmake_minimum_required(VERSION 3.25)
project(borderlands_android LANGUAGES C CXX)

find_package(Python3 COMPONENTS Interpreter REQUIRED)

get_filename_component(BL_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)

set(REXSDK_DIR "${BL_ROOT}/tools/rexglue-sdk-android" CACHE PATH
    "ReXGlue SDK source tree with the Android port (v0.10.0 based)")
if(NOT EXISTS "${REXSDK_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "REXSDK_DIR must point at an Android-enabled ReXGlue v0.10.0 source tree; "
        "got '${REXSDK_DIR}'. Run android/fetch_sdk.sh or pass -DREXSDK_DIR=...")
endif()
if(NOT EXISTS "${BL_ROOT}/generated/default/sources.cmake")
    message(FATAL_ERROR
        "generated/default is missing. Run the host codegen first: "
        "android/codegen_goty.sh")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Same ABI baseline as the reference Android ports: LSE atomics, native ELF TLS
# and 16 KB pages (Android 15+).
# Optional game-only arch override for the ARM target screen. Empty keeps the
# baseline armv8.2-a for the recompiled game; the runtime and registry targets
# stay on the baseline so the A/B measures the generated game code only.
set(BL_ARM_MARCH "" CACHE STRING
    "Optional -march override for the recompiled game; empty keeps armv8.2-a")
set(REXGLUE_ANDROID_MARCH "armv8.2-a" CACHE STRING "" FORCE)
string(APPEND CMAKE_C_FLAGS " -march=armv8.2-a -fno-emulated-tls")
string(APPEND CMAKE_CXX_FLAGS " -march=armv8.2-a -fno-emulated-tls")
string(APPEND CMAKE_SHARED_LINKER_FLAGS
       " -Wl,-z,max-page-size=16384 -Wl,-Bsymbolic-functions")

set(REXGLUE_USE_VULKAN ON CACHE BOOL "" FORCE)
set(REXGLUE_USE_D3D12 OFF CACHE BOOL "" FORCE)
set(REXGLUE_ENABLE_TRACY OFF CACHE BOOL "" FORCE)
set(REXGLUE_ENABLE_PERF_COUNTERS ON CACHE BOOL "" FORCE)
set(REXGLUE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(REXGLUE_VERSION_OVERRIDE "0.10.0-android" CACHE STRING "" FORCE)
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)

add_subdirectory("${REXSDK_DIR}" rexglue-sdk)

set(BL_RECOMP_FLAGS
    -fno-strict-aliasing
    -fno-char8_t
    -ffp-contract=off)

# Opt-in PGO screens: BL_PGO=ON instruments the recompiled game and the app,
# BL_PGO_PROFILE=<file> rebuilds the same sources with the collected profile.
# The 59k-entry registry stays at -O0 and is deliberately not instrumented:
# profile-guided optimization cannot change an unoptimized build.
option(BL_PGO "Instrument the recompiled game and app with Clang PGO" OFF)
set(BL_PGO_PROFILE "" CACHE PATH
    "Clang profile for -fprofile-instr-use (collect with BL_PGO=ON)")

if(BL_PGO)
    set(BL_PGO_COMPILE_FLAGS -fprofile-instr-generate)
    set(BL_PGO_LINK_FLAGS -fprofile-instr-generate)
elseif(BL_PGO_PROFILE)
    set(BL_PGO_COMPILE_FLAGS -fprofile-instr-use=${BL_PGO_PROFILE})
    set(BL_PGO_LINK_FLAGS "")
else()
    set(BL_PGO_COMPILE_FLAGS "")
    set(BL_PGO_LINK_FLAGS "")
endif()

# Opt-in ThinLTO screen: LTO the recompiled game and app, keep the 59k-entry
# registry at -O0 without LTO. The registry is pure initialization and is the
# part of the link with the worst memory/time profile.
option(BL_THINLTO "Build the recompiled game and app with ThinLTO" OFF)
if(BL_THINLTO)
    set(BL_THINLTO_COMPILE_FLAGS -flto=thin)
    set(BL_THINLTO_LINK_FLAGS -flto=thin -Wl,--thinlto-jobs=8)
else()
    set(BL_THINLTO_COMPILE_FLAGS "")
    set(BL_THINLTO_LINK_FLAGS "")
endif()

include("${BL_ROOT}/generated/default/sources.cmake")

# The two registry tables are huge (59k entries) and are pure initialization;
# compiling them at -O3 takes minutes. Give them their own object library with
# an -O0 PCH so the rest of the generated code keeps the -O3 PCH.
set(BL_REGISTRY_SOURCES
    "${BL_ROOT}/generated/default/borderlands_register.cpp"
    "${BL_ROOT}/generated/default/borderlands_init.cpp")
file(GLOB BL_REGISTRY_PARTS CONFIGURE_DEPENDS
    "${BL_ROOT}/generated/default/borderlands_register_part*.cpp")
list(APPEND BL_REGISTRY_SOURCES ${BL_REGISTRY_PARTS})
list(REMOVE_ITEM GENERATED_SOURCES ${BL_REGISTRY_SOURCES})

# The recompiled game code. It is identical in structure to the Windows build,
# only compiled with the NDK. No codegen target here: cross-compiling the host
# tool would produce an Android binary that cannot run during the build.
add_library(borderlands_recomp OBJECT ${GENERATED_SOURCES})
target_include_directories(borderlands_recomp PRIVATE
    "${BL_ROOT}"
    "${BL_ROOT}/src"
    "${BL_ROOT}/generated/default")
target_link_libraries(borderlands_recomp PRIVATE rex::runtime)
rexglue_apply_target_settings(borderlands_recomp)
target_precompile_headers(borderlands_recomp PRIVATE
    "${BL_ROOT}/generated/default/borderlands_pch.h")
# The generated guest code is very large; debug tables are not worth the APK
# size or the link time on a bring-up build.
target_compile_options(borderlands_recomp PRIVATE -g0 ${BL_RECOMP_FLAGS})
if(BL_ARM_MARCH)
    target_compile_options(borderlands_recomp PRIVATE -march=${BL_ARM_MARCH})
endif()
if(BL_PGO OR BL_PGO_PROFILE)
    target_compile_options(borderlands_recomp PRIVATE ${BL_PGO_COMPILE_FLAGS})
endif()
if(BL_THINLTO)
    target_compile_options(borderlands_recomp PRIVATE ${BL_THINLTO_COMPILE_FLAGS})
endif()

add_library(borderlands_registry OBJECT ${BL_REGISTRY_SOURCES})
target_include_directories(borderlands_registry PRIVATE
    "${BL_ROOT}"
    "${BL_ROOT}/src"
    "${BL_ROOT}/generated/default")
target_link_libraries(borderlands_registry PRIVATE rex::runtime)
rexglue_apply_target_settings(borderlands_registry)
target_precompile_headers(borderlands_registry PRIVATE
    "${BL_ROOT}/generated/default/borderlands_pch.h")
target_compile_options(borderlands_registry PRIVATE -O0 -g0 ${BL_RECOMP_FLAGS})

# libmain.so: SDLActivity loads it and calls its exported SDL_main.
add_library(main SHARED
    "${BL_ROOT}/src/main.cpp"
    "${BL_ROOT}/src/borderlands_cvars.cpp"
    "${BL_ROOT}/src/hook_registry.cpp"
    "${BL_ROOT}/src/xam_input_lock.cpp"
    "${BL_ROOT}/src/xam_content_guard.cpp"
    "${BL_ROOT}/src/xam_voice_micarray.cpp"
    "${BL_ROOT}/src/xam_device_stub.cpp"
    "${BL_ROOT}/src/xam_mount_shadow.cpp"
    "${BL_ROOT}/src/movies_empty_basename_guard.cpp"
    "${BL_ROOT}/src/movies_intro_skip.cpp"
    "${BL_ROOT}/src/load_fail_probe.cpp"
    "${BL_ROOT}/src/engine_state_probe.cpp"
    "${BL_ROOT}/src/ue3_system_settings.cpp"
    "${BL_ROOT}/src/d3d9_poll_yield.cpp"
    "${BL_ROOT}/src/xam_dirtydisc_stub.cpp"
    "${BL_ROOT}/src/xam_loader_stub.cpp"
    "${BL_ROOT}/src/xam_media_stub.cpp"
    "${BL_ROOT}/src/xex_privilege_guard.cpp"
    "${BL_ROOT}/src/crash_dump.cpp"
    "${BL_ROOT}/src/thread_affinity.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/touch_gamepad_jni.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/shader_toast_jni.cpp"
    "${BL_ROOT}/src/pgo_profile.cpp")
target_include_directories(main PRIVATE
    "${BL_ROOT}"
    "${BL_ROOT}/src"
    "${BL_ROOT}/generated/default")
target_link_libraries(main PRIVATE borderlands_recomp borderlands_registry
    rex::runtime)
target_compile_options(main PRIVATE -g0 ${BL_RECOMP_FLAGS})
if(BL_PGO)
    target_compile_definitions(main PRIVATE BL_PGO)
    target_link_options(main PRIVATE ${BL_PGO_LINK_FLAGS}
                        -Wl,--wrap=__llvm_profile_initialize)
    # The Android compiler-rt runtime has no profile constructor, so
    # StartProfileWriter() cannot establish a filename. Rewrite getCurFilename()
    # to return the local kProfileDefaultName string on the unstripped library
    # before it is stripped and packaged.
    add_custom_command(TARGET main POST_BUILD
        COMMAND ${Python3_EXECUTABLE}
                "${BL_ROOT}/tools/patch_profile_runtime.py"
                "$<TARGET_FILE:main>"
        VERBATIM)
endif()
if(BL_PGO OR BL_PGO_PROFILE)
    target_compile_options(main PRIVATE ${BL_PGO_COMPILE_FLAGS})
endif()
if(BL_THINLTO)
    target_compile_options(main PRIVATE ${BL_THINLTO_COMPILE_FLAGS})
    target_link_options(main PRIVATE ${BL_THINLTO_LINK_FLAGS})
endif()
# rex_app.cpp includes imgui.h and renderdoc_app.h; rexruntime links both
# privately, so their include directories do not propagate to the game target.
if(TARGET imgui)
    target_include_directories(main PRIVATE
        $<TARGET_PROPERTY:imgui,INTERFACE_INCLUDE_DIRECTORIES>)
endif()
if(TARGET renderdoc)
    target_include_directories(main PRIVATE
        $<TARGET_PROPERTY:renderdoc,INTERFACE_INCLUDE_DIRECTORIES>)
endif()
rexglue_configure_target(main GPU_PLUGINS xenos)
