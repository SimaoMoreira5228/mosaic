add_library(mosaic_mir
    src/dump/body.cpp
    src/verify/obligations.cpp
    src/verify/structure.cpp
    src/verify/types.cpp
    src/dump/value.cpp
    src/lower/adt.cpp
    src/lower/builder.cpp
    src/lower/call.cpp
    src/lower/early.cpp
    src/lower/closure.cpp
    src/lower/cleanup.cpp
    src/lower/construct.cpp
    src/lower/control.cpp
    src/lower/copy.cpp
    src/lower/expr.cpp
    src/lower/function.cpp
    src/lower/generics.cpp
    src/lower/iterate.cpp
    src/lower/match.cpp
    src/lower/operand.cpp
    src/lower/operator.cpp
    src/lower/package.cpp
    src/lower/pattern.cpp
    src/lower/place.cpp
    src/lower/try.cpp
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
