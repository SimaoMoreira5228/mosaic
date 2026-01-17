add_executable(mosaic src/main.cpp)
target_link_libraries(mosaic PRIVATE mosaic::front mosaic::fmt mosaic::sema mosaic::mir mosaic::own mosaic::interp)
mosaic_target_warnings(mosaic)

if(MOSAIC_BUILD_TESTS)
    set(fmt_golden ${CMAKE_CURRENT_SOURCE_DIR}/../fmt/tests/golden)
    set(front_golden ${CMAKE_CURRENT_SOURCE_DIR}/../front/tests/golden)

    set(own_golden ${CMAKE_CURRENT_SOURCE_DIR}/../own/tests/golden)

    file(GLOB fmt_expected CONFIGURE_DEPENDS ${fmt_golden}/*/expected.mos)

    add_test(NAME golden.fmt.cli_check_formatted COMMAND mosaic fmt --check ${fmt_expected})

    add_test(NAME golden.fmt.cli_check_unformatted
        COMMAND mosaic fmt --check ${fmt_golden}/spacing/input.mos
    )
    set_tests_properties(golden.fmt.cli_check_unformatted PROPERTIES WILL_FAIL TRUE)

    add_test(NAME golden.fmt.cli_syntax_errors
        COMMAND mosaic fmt --check ${front_golden}/lifetime_reserved.mos
    )
    set_tests_properties(golden.fmt.cli_syntax_errors PROPERTIES WILL_FAIL TRUE)

    add_test(NAME golden.fmt.cli_in_place
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DINPUT=${fmt_golden}/spacing/input.mos
            -DEXPECTED=${fmt_golden}/spacing/expected.mos
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/fmt_in_place
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/fmt_in_place.cmake
    )

    add_test(NAME golden.own.cli_check_accepted
        COMMAND mosaic check --verify-each ${own_golden}/accepted.mos
    )

    add_test(NAME golden.own.cli_check_rejected COMMAND mosaic check ${own_golden}/spec_examples.mos)
    set_tests_properties(golden.own.cli_check_rejected PROPERTIES WILL_FAIL TRUE)

    set(interp_tests ${CMAKE_CURRENT_SOURCE_DIR}/../interp/tests)
    file(GLOB interp_programs CONFIGURE_DEPENDS ${interp_tests}/golden/*.mos)

    foreach(interp_program IN LISTS interp_programs)
        get_filename_component(interp_name ${interp_program} NAME_WE)
        add_test(NAME golden.interp.${interp_name}
            COMMAND ${CMAKE_COMMAND}
                -DRUNNER=$<TARGET_FILE:mosaic>
                -DRUNNER_ARGS=run
                -DPROGRAM=${interp_program}
                -DEXPECTED=${interp_tests}/golden/${interp_name}.expected
                -P ${interp_tests}/run_golden.cmake
        )
    endforeach()

    add_test(NAME golden.interp.cli_package
        COMMAND ${CMAKE_COMMAND}
            -DRUNNER=$<TARGET_FILE:mosaic>
            -DRUNNER_ARGS=run
            -DPROGRAM=${interp_tests}/package
            -DEXPECTED=${interp_tests}/package.expected
            -P ${interp_tests}/run_golden.cmake
    )

    add_test(NAME golden.interp.cli_trace
        COMMAND ${CMAKE_COMMAND}
            -DRUNNER=$<TARGET_FILE:mosaic>
            "-DRUNNER_ARGS=run --trace"
            -DPROGRAM=${interp_tests}/golden/exit_code.mos
            -DEXPECTED=${interp_tests}/trace.expected
            -P ${interp_tests}/run_golden.cmake
    )
endif()
