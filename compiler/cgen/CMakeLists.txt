add_library(mosaic_cgen
    src/abi/abi.cpp
    src/abi/symbol.cpp
    src/abi/define.cpp
    src/abi/header.cpp
    src/emit/expr/arith.cpp
    src/emit/expr/call.cpp
    src/emit/expr/cast.cpp
    src/emit/expr/concurrency.cpp
    src/emit/expr/equality.cpp
    src/emit/expr/foreign.cpp
    src/emit/expr/glue.cpp
    src/emit/expr/place.cpp
    src/emit/expr/rvalue.cpp
    src/emit/function/function.cpp
    src/emit/function/state.cpp
    src/emit/function/test.cpp
    src/emit/generator.cpp
    src/emit/generator_methods.cpp
    src/emit/output/export.cpp
    src/emit/output/print.cpp
    src/runtime/concurrency.cpp
    src/runtime/concurrency_posix.cpp
    src/runtime/concurrency_win32.cpp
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
