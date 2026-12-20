add_library(mosaic_c_analyze
    src/contract_analysis.cpp
    src/ownership.cpp
    src/summary.cpp
)
add_library(mosaic::c_analyze ALIAS mosaic_c_analyze)
target_include_directories(mosaic_c_analyze PUBLIC src)
target_include_directories(mosaic_c_analyze SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS} ${CLANG_INCLUDE_DIRS})
target_link_libraries(mosaic_c_analyze
    PUBLIC mosaic::c_contract
    PRIVATE ${MOSAIC_CLANG_LIBRARIES} ${MOSAIC_LLVM_LIBRARIES}
)
target_compile_definitions(mosaic_c_analyze PRIVATE
    MOSAIC_CLANG_RESOURCE_DIR="${MOSAIC_CLANG_RESOURCE_DIR}"
)
if(NOT MSVC)
    target_compile_options(mosaic_c_analyze PRIVATE -Wno-error=nonnull)
endif()

mosaic_target_warnings(mosaic_c_analyze)
