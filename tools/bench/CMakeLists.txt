add_library(mosaic_bench_lib STATIC
    src/bench/cli/options.cpp
    src/bench/corpus/corpus.cpp
    src/bench/corpus/examples.cpp
    src/bench/corpus/source.cpp
    src/bench/corpus/synthetic.cpp
    src/bench/counters/counters.cpp
    src/bench/report/baseline.cpp
    src/bench/report/json.cpp
    src/bench/report/table.cpp
    src/bench/runner/phases.cpp
    src/bench/runner/runner.cpp
    src/bench/runner/staged.cpp
    src/bench/runner/stats.cpp
)
target_include_directories(mosaic_bench_lib PUBLIC src)
target_link_libraries(mosaic_bench_lib PUBLIC mosaic::front mosaic::fmt mosaic::sema mosaic::mir mosaic::own mosaic::cgen mosaic::stdlib)
mosaic_target_warnings(mosaic_bench_lib)

set(MOSAIC_BENCH_FRONT_GOLDEN ${CMAKE_CURRENT_SOURCE_DIR}/../../compiler/front/tests/golden)
set(MOSAIC_BENCH_SEMA_GOLDEN ${CMAKE_CURRENT_SOURCE_DIR}/../../compiler/sema/tests/golden)

add_executable(mosaic_bench src/bench/main.cpp)
target_link_libraries(mosaic_bench PRIVATE mosaic_bench_lib)
target_compile_definitions(mosaic_bench PRIVATE
    MOSAIC_BENCH_FRONT_GOLDEN_DIR="${MOSAIC_BENCH_FRONT_GOLDEN}"
    MOSAIC_BENCH_SEMA_GOLDEN_DIR="${MOSAIC_BENCH_SEMA_GOLDEN}"
)
mosaic_target_warnings(mosaic_bench)

if(MOSAIC_BUILD_TESTS)
    find_program(MOSAIC_PERFORMANCE_PYTHON python3)
    if(MOSAIC_PERFORMANCE_PYTHON)
        add_test(NAME performance.kernels
            COMMAND ${MOSAIC_PERFORMANCE_PYTHON}
                ${CMAKE_CURRENT_SOURCE_DIR}/kernels/gate.py
                --mosaic $<TARGET_FILE:mosaic>
                --cc ${CMAKE_C_COMPILER}
                --repetitions 1
        )
        set_tests_properties(performance.kernels PROPERTIES RUN_SERIAL TRUE)
    endif()

    mosaic_add_unit_tests(mosaic_bench_tests
        tests/baseline.cpp
        tests/determinism.cpp
    )
    target_link_libraries(mosaic_bench_tests PRIVATE mosaic_bench_lib)
    target_compile_definitions(mosaic_bench_tests PRIVATE
        MOSAIC_BENCH_FRONT_GOLDEN_DIR="${MOSAIC_BENCH_FRONT_GOLDEN}"
        MOSAIC_BENCH_SEMA_GOLDEN_DIR="${MOSAIC_BENCH_SEMA_GOLDEN}"
    )
endif()
