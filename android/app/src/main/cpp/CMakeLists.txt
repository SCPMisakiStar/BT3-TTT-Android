cmake_minimum_required(VERSION 3.22.1)

project(dragonlr_android LANGUAGES CXX)

add_library(dragonlr_android SHARED
    native-lib.cpp
    ../../../../../runtime/ui/window.cpp
    ../../../../../runtime/ui/window_android.cpp
)

target_compile_features(dragonlr_android PRIVATE cxx_std_17)
target_include_directories(dragonlr_android PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../../../../../runtime
)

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
