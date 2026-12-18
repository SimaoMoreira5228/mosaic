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
target_link_libraries(mosaic_c_import PRIVATE
    ${MOSAIC_CLANG_LIBRARIES}
    ${MOSAIC_LLVM_LIBRARIES}
)
target_compile_definitions(mosaic_c_import PRIVATE
    MOSAIC_CLANG_RESOURCE_DIR="${MOSAIC_CLANG_RESOURCE_DIR}"
    MOSAIC_TOOLCHAIN_ID="${MOSAIC_TOOLCHAIN_ID}"
)
if(NOT MSVC)
    target_compile_options(mosaic_c_import PRIVATE -Wno-error=nonnull)
endif()

mosaic_target_warnings(mosaic_c_import)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_c_import_tests
        tests/macro_function.cpp
    )
    target_link_libraries(mosaic_c_import_tests PRIVATE mosaic::c_import)
endif()
