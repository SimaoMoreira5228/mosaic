add_library(mosaic_cgen
    src/abi/abi.cpp
    src/abi/define.cpp
    src/abi/header.cpp
    src/emit/arith.cpp
    src/emit/call.cpp
    src/emit/cast.cpp
    src/emit/equality.cpp
    src/emit/export.cpp
    src/emit/function.cpp
    src/emit/generator.cpp
    src/emit/place.cpp
    src/emit/print.cpp
    src/emit/rvalue.cpp
    src/emit/state.cpp
    src/emit/test.cpp
    src/runtime/core.cpp
    src/runtime/numeric.cpp
    src/runtime/print.cpp
    src/text/buffer.cpp
    src/types/ctypes.cpp
)
add_library(mosaic::cgen ALIAS mosaic_cgen)
target_include_directories(mosaic_cgen PUBLIC src)
target_link_libraries(mosaic_cgen PUBLIC mosaic::interp)
mosaic_target_warnings(mosaic_cgen)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_cgen_tests
        tests/emit.cpp
        tests/emit_exports.cpp
    )
    target_link_libraries(mosaic_cgen_tests PRIVATE mosaic::cgen mosaic::own)
endif()
