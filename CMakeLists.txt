# nuonrecomp - static-recompilation toolkit for NUON (VM Labs MPE) games.
#
# Builds:
#   * mperecomp  - the recompiler CLI (containers, MPE decoder; emitter next).
#
# A game repo consumes this via `add_subdirectory(nuonrecomp)` (git submodule).
cmake_minimum_required(VERSION 3.16)
project(nuonrecomp C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

add_library(mpeimage STATIC tools/mperecomp/image.c tools/mperecomp/mpe_decode.c tools/mperecomp/flow.c)
target_include_directories(mpeimage PUBLIC tools/mperecomp)

add_executable(mperecomp tools/mperecomp/main.c)
target_link_libraries(mperecomp PRIVATE mpeimage)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    enable_testing()
    add_executable(test_image tests/test_image.c)
    target_link_libraries(test_image PRIVATE mpeimage)
    add_test(NAME test_image COMMAND test_image)
    add_executable(test_decode tests/test_decode.c)
    target_link_libraries(test_decode PRIVATE mpeimage)
    add_test(NAME test_decode COMMAND test_decode)
endif()
