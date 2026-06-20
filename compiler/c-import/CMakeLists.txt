find_program(LLVM_CONFIG_EXECUTABLE NAMES llvm-config)
if(NOT LLVM_CONFIG_EXECUTABLE)
    message(FATAL_ERROR "compiler/c-import needs llvm-config")
endif()

execute_process(
    COMMAND "${LLVM_CONFIG_EXECUTABLE}" --cmakedir
    OUTPUT_VARIABLE LLVM_CMAKE_DIR
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE LLVM_CMAKE_RESULT
)
if(NOT LLVM_CMAKE_RESULT EQUAL 0)
    message(FATAL_ERROR "llvm-config --cmakedir failed")
endif()

list(APPEND CMAKE_PREFIX_PATH "${LLVM_CMAKE_DIR}")
find_package(LLVM CONFIG REQUIRED)
find_package(Clang CONFIG REQUIRED)

add_library(mosaic_c_import
    src/importer.cpp
    src/translation.cpp
    src/macro/macro_expression.cpp
    src/macro/macro_function.cpp
    src/macro/macro_literals.cpp
    src/macro/macros.cpp
    src/type/types.cpp
    src/record/bitfields.cpp
    src/emit/emit.cpp
    src/names/names.cpp
)
add_library(mosaic::c_import ALIAS mosaic_c_import)
target_include_directories(mosaic_c_import PUBLIC src)
target_include_directories(mosaic_c_import SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS} ${CLANG_INCLUDE_DIRS})
target_link_libraries(mosaic_c_import PRIVATE clang-cpp LLVM)
target_compile_options(mosaic_c_import PRIVATE -Wno-error=nonnull)

find_program(CLANG_EXECUTABLE NAMES clang)
if(CLANG_EXECUTABLE)
    execute_process(
        COMMAND "${CLANG_EXECUTABLE}" -print-resource-dir
        OUTPUT_VARIABLE MOSAIC_CLANG_RESOURCE_DIR
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE CLANG_RESOURCE_RESULT
    )
    if(CLANG_RESOURCE_RESULT EQUAL 0 AND NOT MOSAIC_CLANG_RESOURCE_DIR STREQUAL "")
        file(TO_CMAKE_PATH "${MOSAIC_CLANG_RESOURCE_DIR}" MOSAIC_CLANG_RESOURCE_DIR)
        target_compile_definitions(
            mosaic_c_import PRIVATE MOSAIC_CLANG_RESOURCE_DIR="${MOSAIC_CLANG_RESOURCE_DIR}"
        )
    endif()
endif()

mosaic_target_warnings(mosaic_c_import)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_c_import_tests
        tests/macro_function.cpp
    )
    target_link_libraries(mosaic_c_import_tests PRIVATE mosaic::c_import)
endif()
