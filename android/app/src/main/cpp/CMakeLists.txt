cmake_minimum_required(VERSION 3.22.1)

project(dragonlr_android LANGUAGES C CXX)

# The APK is a "debug" variant (applicationIdSuffix .debug), and AGP then builds the native code with -O0: the CPU rasterizer,
# the scheduler and the ATRAC3 decoder ran ~10x slower than they should (6 fps in the user's log). Optimise every config.
set(CMAKE_C_FLAGS_DEBUG "-O2 -g0 -DNDEBUG" CACHE STRING "" FORCE)
set(CMAKE_CXX_FLAGS_DEBUG "-O2 -g0 -DNDEBUG" CACHE STRING "" FORCE)
# Setting the cache variable proved not to be enough on the device (same timings as -O0), so also pass -O2 as a plain compile option:
# those come after the per-config flags on the command line and win. Generated game units still override this with -O1 below.
add_compile_options(-O2 -g0)
add_link_options(-Wl,--strip-all -Wl,--gc-sections)   # the debug APK was shipping debug info; smaller APK, same code

set(DRAGONLR_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../../")
set(RUNTIME_DIR "${DRAGONLR_ROOT}/runtime")
# generated/src is made locally from the user's own ISO (tools/android_prepare.py, run by the Gradle task prepareTttData) and is git-ignored
set(GENERATED_DIR "${DRAGONLR_ROOT}/generated/src" CACHE PATH "Recompiled game sources")
option(TTT_GLES_RASTER "Use the OpenGL ES rasterizer instead of the CPU one (experimental)" OFF)

add_library(dragonlr_android SHARED
    native-lib.cpp
    "${RUNTIME_DIR}/ui/window.cpp"
    "${RUNTIME_DIR}/ui/window_android.cpp"
)

# ATRAC3 decoder used by the importer (Android cannot compile or run helper programs)
add_library(at3conv SHARED at3conv.cpp)
target_compile_features(at3conv PRIVATE cxx_std_17)
target_include_directories(at3conv PRIVATE "${RUNTIME_DIR}")

target_compile_features(dragonlr_android PRIVATE cxx_std_17)
target_include_directories(dragonlr_android PRIVATE "${RUNTIME_DIR}")

# The recompiler emits these translation units on the host after the user prepares
# their own game data. Keep the Android app shell buildable before that step.
file(GLOB GAME_GENERATED_SOURCES CONFIGURE_DEPENDS "${GENERATED_DIR}/*.cpp")
if(EXISTS "${GENERATED_DIR}/game_data.cpp" AND EXISTS "${GENERATED_DIR}/tablas.cpp" AND GAME_GENERATED_SOURCES)
    target_sources(dragonlr_android PRIVATE
        "${RUNTIME_DIR}/core/boot.cpp"
        "${RUNTIME_DIR}/core/hooks.cpp"
        "${RUNTIME_DIR}/core/threads.cpp"
        "${RUNTIME_DIR}/cpu/vfpu.cpp"
        "${RUNTIME_DIR}/cpu/mips_interpreter.cpp"
        "${RUNTIME_DIR}/gpu/ge.cpp"
        "${RUNTIME_DIR}/gpu/gpu.cpp"
        "${RUNTIME_DIR}/net/online.cpp"
        "${RUNTIME_DIR}/net/udp.cpp"
        "${RUNTIME_DIR}/ui/android_ui_stubs.cpp"
        ${GAME_GENERATED_SOURCES}
    )
    # libjuice (ICE for online play), built as C like the desktop Makefile does
    file(GLOB JUICE_SOURCES "${RUNTIME_DIR}/net/juice/*.c")
    add_library(juice_static STATIC ${JUICE_SOURCES})
    target_include_directories(juice_static PRIVATE "${RUNTIME_DIR}/net/juice")
    target_compile_definitions(juice_static PRIVATE JUICE_STATIC NO_SERVER)
    target_compile_options(juice_static PRIVATE -O2 -w)
    target_link_libraries(dragonlr_android PRIVATE juice_static)
    target_link_options(dragonlr_android PRIVATE -Wl,--error-limit=0)   # (list every missing symbol at once)
    # the generated game code is huge: -O1 like the desktop build (half the compile time)
    set_source_files_properties(${GAME_GENERATED_SOURCES} PROPERTIES COMPILE_OPTIONS "-O1")
    if(TTT_GLES_RASTER)
        target_compile_definitions(dragonlr_android PRIVATE TTT_ANDROID_GLES_RASTER=1)
    endif()
    target_include_directories(dragonlr_android PRIVATE "${GENERATED_DIR}")
    target_compile_definitions(dragonlr_android PRIVATE DRAGONLR_RUNTIME_AVAILABLE=1)
    message(STATUS "DragonLR: generated TTT runtime sources found; enabling Android runtime")
else()
    message(STATUS "DragonLR: generated/src game units missing; building Android EGL/input test shell")
endif()

find_library(android_log log REQUIRED)
find_library(android_native android REQUIRED)
find_library(android_egl EGL REQUIRED)
find_library(android_gles GLESv3 REQUIRED)
find_library(android_aaudio aaudio REQUIRED)
find_library(android_vulkan vulkan REQUIRED)

target_link_libraries(dragonlr_android PRIVATE
    ${android_native}
    ${android_egl}
    ${android_gles}
    ${android_aaudio}
    ${android_vulkan}
    ${android_log}
)
