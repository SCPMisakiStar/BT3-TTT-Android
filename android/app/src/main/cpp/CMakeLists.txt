cmake_minimum_required(VERSION 3.22.1)

project(dragonlr_android LANGUAGES C CXX)

set(DRAGONLR_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../../")
set(RUNTIME_DIR "${DRAGONLR_ROOT}/runtime")
set(GENERATED_DIR "${DRAGONLR_ROOT}/generated/src")

add_library(dragonlr_android SHARED
    native-lib.cpp
    "${RUNTIME_DIR}/ui/window.cpp"
    "${RUNTIME_DIR}/ui/window_android.cpp"
)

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
        "${RUNTIME_DIR}/gpu/ge.cpp"
        "${RUNTIME_DIR}/gpu/gpu.cpp"
        "${RUNTIME_DIR}/net/online.cpp"
        "${RUNTIME_DIR}/net/udp.cpp"
        ${GAME_GENERATED_SOURCES}
    )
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

target_link_libraries(dragonlr_android PRIVATE
    ${android_native}
    ${android_egl}
    ${android_gles}
    ${android_aaudio}
    ${android_log}
)
