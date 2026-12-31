cmake_minimum_required(VERSION 3.25)

project(mosaic VERSION 0.1.19 LANGUAGES C CXX)

option(MOSAIC_WERROR "Treat warnings as errors" OFF)
option(MOSAIC_LINK_COMPILE_COMMANDS "Link compile_commands.json into the source root" ON)
option(MOSAIC_BUILD_TESTS "Build the test suites" ON)
option(MOSAIC_BUILD_BENCH "Build the compile-speed benchmark" ON)
option(MOSAIC_BUILD_FUZZ "Build the differential fuzzer" ON)
option(MOSAIC_TEST_LIVE_NETWORK "Run tests that access the live network" OFF)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(WIN32)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/Zc:preprocessor)
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

include(cmake/Warnings.cmake)
include(cmake/MosaicLLVM.cmake)

if(MOSAIC_LINK_COMPILE_COMMANDS AND CMAKE_EXPORT_COMPILE_COMMANDS)
    file(CREATE_LINK
        "${CMAKE_BINARY_DIR}/compile_commands.json"
        "${CMAKE_SOURCE_DIR}/compile_commands.json"
        SYMBOLIC
    )
endif()

if(MOSAIC_BUILD_TESTS)
    include(cmake/GoogleTest.cmake)
    include(cmake/MosaicTests.cmake)
    enable_testing()
endif()

add_subdirectory(compiler/base)
add_subdirectory(compiler/front)
add_subdirectory(compiler/fmt)
add_subdirectory(compiler/sema)
add_subdirectory(compiler/mir)
add_subdirectory(compiler/meta)
add_subdirectory(compiler/own)
add_subdirectory(compiler/interp)
add_subdirectory(compiler/cgen)
add_subdirectory(compiler/stdlib)
add_subdirectory(compiler/c-import)
add_subdirectory(compiler/c-contract)
add_subdirectory(compiler/toolchain)
add_subdirectory(compiler/audit)
add_subdirectory(compiler/c-analyze)
add_subdirectory(compiler/driver)
add_subdirectory(compiler/acceptance)

if(MOSAIC_BUILD_TESTS)
    find_program(MOSAIC_TREE_SITTER_EXECUTABLE tree-sitter)
    if(MOSAIC_TREE_SITTER_EXECUTABLE)
        add_test(
            NAME grammar.tree-sitter
            COMMAND ${CMAKE_COMMAND}
                -DTREE_SITTER=${MOSAIC_TREE_SITTER_EXECUTABLE}
                -DGRAMMAR_DIR=${CMAKE_SOURCE_DIR}/tools/tree-sitter-mosaic
                -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
                -DWORK_DIR=${CMAKE_BINARY_DIR}/tree-sitter-mosaic
                -P ${CMAKE_SOURCE_DIR}/tools/tree-sitter-mosaic/tests/parse_all.cmake
        )
    endif()
endif()

if(MOSAIC_BUILD_BENCH)
    add_subdirectory(tools/bench)
endif()

if(MOSAIC_BUILD_FUZZ)
    add_subdirectory(tools/fuzz)
endif()
