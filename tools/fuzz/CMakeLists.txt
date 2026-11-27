add_library(mosaic_fuzz_lib STATIC
    src/fuzz/campaign/campaign.cpp
    src/fuzz/cli/options.cpp
    src/fuzz/corpus/corpus.cpp
    src/fuzz/gen/body.cpp
    src/fuzz/gen/body_borrow.cpp
    src/fuzz/gen/body_control.cpp
    src/fuzz/gen/body_owned.cpp
    src/fuzz/gen/prelude.cpp
    src/fuzz/gen/pool_function.cpp
    src/fuzz/gen/program.cpp
    src/fuzz/gen/vec_function.cpp
    src/fuzz/minimize/minimize.cpp
    src/fuzz/oracle/ledger.cpp
    src/fuzz/oracle/oracle.cpp
    src/fuzz/oracle/process.cpp
)
target_include_directories(mosaic_fuzz_lib PUBLIC src)
find_package(Threads REQUIRED)
target_link_libraries(mosaic_fuzz_lib PUBLIC Threads::Threads)
mosaic_target_warnings(mosaic_fuzz_lib)

add_executable(mosaic_fuzz src/fuzz/main.cpp)
target_link_libraries(mosaic_fuzz PRIVATE mosaic_fuzz_lib)
mosaic_target_warnings(mosaic_fuzz)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_fuzz_tests
        tests/determinism.cpp
        tests/ledger.cpp
        tests/minimize.cpp
    )
    target_link_libraries(mosaic_fuzz_tests PRIVATE mosaic_fuzz_lib)

    add_test(NAME fuzz.smoke
        COMMAND mosaic_fuzz
            --mosaic $<TARGET_FILE:mosaic>
            --work ${CMAKE_CURRENT_BINARY_DIR}/smoke
            --seed 1
            --count 40
            --jobs 2
            --c-every 20
            --no-minimize
    )

    foreach(sensitivity IN ITEMS dead_read clean)
        add_test(NAME fuzz.sensitivity.${sensitivity}
            COMMAND mosaic_fuzz
                --mosaic $<TARGET_FILE:mosaic>
                --work ${CMAKE_CURRENT_BINARY_DIR}/sensitivity_${sensitivity}
                --c-every 0
                --evaluate ${CMAKE_CURRENT_SOURCE_DIR}/tests/sensitivity/${sensitivity}.mos
        )
    endforeach()
    set_tests_properties(fuzz.sensitivity.dead_read PROPERTIES
        PASS_REGULAR_EXPRESSION "finding: dead-read"
    )
    set_tests_properties(fuzz.sensitivity.clean PROPERTIES
        PASS_REGULAR_EXPRESSION "finding: none"
    )
endif()
