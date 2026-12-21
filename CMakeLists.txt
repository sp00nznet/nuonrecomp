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

add_library(mpeimage STATIC tools/mperecomp/image.c tools/mperecomp/mpe_decode.c tools/mperecomp/flow.c tools/mperecomp/emit.c)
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

# nuon_recomp(<target> <program.cof> [BLOBS name:src:size:vaddr:entry ...]
#             [BLOBTABS name:table:count:vaddr ...]):
# recompile a program, and any code it copies into other MPEs, at build time
# and link it with the runtime. Generated C lands in the build tree only.
set(NUON_RECOMP_DIR ${CMAKE_CURRENT_LIST_DIR} CACHE INTERNAL "nuonrecomp source dir")
function(nuon_recomp target cof)
    cmake_parse_arguments(NR "" "" "BLOBS;BLOBTABS" ${ARGN})
    set(blobargs)
    foreach(b ${NR_BLOBS})
        list(APPEND blobargs --blob ${b})
    endforeach()
    foreach(b ${NR_BLOBTABS})
        list(APPEND blobargs --blobtab ${b})
    endforeach()
    set(gen ${CMAKE_CURRENT_BINARY_DIR}/${target}_gen)
    set(outs ${gen}/funcs.c)
    foreach(i RANGE 15)                 # MPE_EMIT_FILES in tools/mperecomp/main.c
        string(LENGTH "${i}" len)
        if(len EQUAL 1)
            list(APPEND outs ${gen}/code_00${i}.c)
        else()
            list(APPEND outs ${gen}/code_0${i}.c)
        endif()
    endforeach()
    add_custom_command(OUTPUT ${outs}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${gen}
        COMMAND mperecomp emit ${cof} ${gen} ${blobargs}
        DEPENDS mperecomp ${cof}
        COMMENT "Recompiling ${cof}")
    add_executable(${target} ${outs} ${NUON_RECOMP_DIR}/runtime/mpe_rt.c ${NUON_RECOMP_DIR}/runtime/mpe_bios.c ${NUON_RECOMP_DIR}/runtime/mpe_video.c ${NUON_RECOMP_DIR}/runtime/mpe_main.c)
    target_include_directories(${target} PRIVATE ${NUON_RECOMP_DIR}/runtime ${gen})
    target_link_libraries(${target} PRIVATE mpeimage)
    if(WIN32)
        target_link_libraries(${target} PRIVATE user32 gdi32)
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE /bigobj /wd4102)   # unused labels are normal here
    endif()
endfunction()
