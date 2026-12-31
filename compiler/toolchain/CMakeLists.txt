add_library(mosaic_toolchain
    src/compile.cpp
    src/link.cpp
)
add_library(mosaic::toolchain ALIAS mosaic_toolchain)
target_include_directories(mosaic_toolchain PUBLIC src)
target_include_directories(mosaic_toolchain SYSTEM PRIVATE
    ${LLVM_INCLUDE_DIRS}
    ${CLANG_INCLUDE_DIRS}
    ${LLD_INCLUDE_DIRS}
)
target_compile_definitions(mosaic_toolchain PRIVATE
    MOSAIC_TOOLCHAIN_VERSION="${MOSAIC_LLVM_VERSION}"
    MOSAIC_TOOLCHAIN_ID="${MOSAIC_TOOLCHAIN_ID}"
    MOSAIC_CLANG_RESOURCE_DIR="${MOSAIC_CLANG_RESOURCE_DIR}"
)
target_link_libraries(mosaic_toolchain PRIVATE
    mosaic::base
    ${MOSAIC_CLANG_LIBRARIES}
    ${MOSAIC_LLD_LIBRARIES}
    ${MOSAIC_LLVM_LIBRARIES}
)
if(WIN32)
    target_sources(mosaic_toolchain PRIVATE src/windows_manifest_stub.cpp)
endif()
if(NOT MSVC)
    target_compile_options(mosaic_toolchain PRIVATE
        -fvisibility=hidden
        -Wno-error=nonnull
    )
endif()
mosaic_target_warnings(mosaic_toolchain)
