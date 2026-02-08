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

add_library(mosaic_c_import src/importer.cpp)
add_library(mosaic::c_import ALIAS mosaic_c_import)
target_include_directories(mosaic_c_import PUBLIC src)
target_include_directories(mosaic_c_import SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS} ${CLANG_INCLUDE_DIRS})
target_link_libraries(mosaic_c_import PRIVATE clang-cpp LLVM)
target_compile_options(mosaic_c_import PRIVATE -Wno-error=nonnull)
mosaic_target_warnings(mosaic_c_import)
