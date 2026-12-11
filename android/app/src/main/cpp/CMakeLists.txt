cmake_minimum_required(VERSION 3.22.1)

project(dragonlr_android LANGUAGES CXX)

add_library(
    dragonlr_android
    SHARED
    native-lib.cpp
)

target_compile_features(dragonlr_android PRIVATE cxx_std_17)

find_library(android_log log REQUIRED)
find_library(android_gles GLESv3 REQUIRED)

target_link_libraries(
    dragonlr_android
    PRIVATE
    ${android_gles}
    ${android_log}
)
