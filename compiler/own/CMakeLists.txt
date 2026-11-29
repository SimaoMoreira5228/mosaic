add_library(mosaic_own
    src/borrow_origin.cpp
    src/analyze/access.cpp
    src/analyze/explain.cpp
    src/analyze/glue.cpp
    src/analyze/linear.cpp
    src/analyze/liveness.cpp
    src/analyze/paths.cpp
    src/analyze/solve.cpp
    src/analyze/stores.cpp
    src/analyze/transfer.cpp
    src/check.cpp
    src/validate/linear.cpp
    src/validate/liveness.cpp
    src/validate/origin.cpp
    src/validate/replay.cpp
    src/validate/stores.cpp
    src/validate/validate.cpp
)
add_library(mosaic::own ALIAS mosaic_own)
target_include_directories(mosaic_own PUBLIC src)
target_link_libraries(mosaic_own PUBLIC mosaic::mir)
mosaic_target_warnings(mosaic_own)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_own_tests
        tests/analysis.cpp
        tests/closures.cpp
        tests/late_defer.cpp
        tests/linear.cpp
        tests/linear_generic.cpp
        tests/validator.cpp
    )
    target_link_libraries(mosaic_own_tests PRIVATE mosaic::own)

    add_executable(mosaic_own_golden tests/golden_runner.cpp)
    mosaic_target_warnings(mosaic_own_golden)
    target_link_libraries(mosaic_own_golden PRIVATE mosaic::own)

    file(GLOB golden_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/golden/*.mos)
    foreach(golden_source IN LISTS golden_sources)
        get_filename_component(golden_name ${golden_source} NAME_WE)
        add_test(NAME golden.own.${golden_name} COMMAND mosaic_own_golden ${golden_source})
    endforeach()
endif()
