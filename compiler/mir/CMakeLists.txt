add_library(mosaic_mir
    src/dump/body.cpp
    src/verify/obligations.cpp
    src/verify/structure.cpp
    src/verify/types.cpp
    src/dump/value.cpp
    src/lower/expr/adt.cpp
    src/lower/function/builder.cpp
    src/lower/expr/call.cpp
    src/lower/function/early.cpp
    src/lower/function/closure.cpp
    src/lower/control/cleanup.cpp
    src/lower/expr/construct.cpp
    src/lower/expr/default.cpp
    src/lower/expr/format.cpp
    src/lower/control/control.cpp
    src/lower/expr/copy.cpp
    src/lower/expr/expr.cpp
    src/lower/function/function.cpp
    src/lower/function/generics.cpp
    src/lower/control/iterate.cpp
    src/lower/control/iterate_calls.cpp
    src/lower/control/match.cpp
    src/lower/expr/operand.cpp
    src/lower/expr/operator.cpp
    src/lower/function/package.cpp
    src/lower/control/destructure.cpp
    src/lower/control/pattern.cpp
    src/lower/expr/place.cpp
    src/lower/control/try.cpp
)
add_library(mosaic::mir ALIAS mosaic_mir)
target_include_directories(mosaic_mir PUBLIC src)
target_link_libraries(mosaic_mir PUBLIC mosaic::sema)
mosaic_target_warnings(mosaic_mir)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_mir_tests
        tests/lower_basic.cpp
        tests/lower_cleanup.cpp
        tests/lower_closures.cpp
        tests/lower_control.cpp
        tests/verify.cpp
    )
    target_link_libraries(mosaic_mir_tests PRIVATE mosaic::mir)

    add_executable(mosaic_mir_golden tests/golden_runner.cpp)
    mosaic_target_warnings(mosaic_mir_golden)
    target_link_libraries(mosaic_mir_golden PRIVATE mosaic::mir)

    file(GLOB golden_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/golden/*.mos)
    foreach(golden_source IN LISTS golden_sources)
        get_filename_component(golden_name ${golden_source} NAME_WE)
        add_test(NAME golden.mir.${golden_name} COMMAND mosaic_mir_golden ${golden_source})
    endforeach()
endif()
