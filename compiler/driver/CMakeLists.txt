add_executable(mosaic src/main.cpp)
target_link_libraries(mosaic PRIVATE mosaic::front mosaic::fmt mosaic::sema mosaic::mir)
mosaic_target_warnings(mosaic)

if(MOSAIC_BUILD_TESTS)
    set(fmt_golden ${CMAKE_CURRENT_SOURCE_DIR}/../fmt/tests/golden)
    set(front_golden ${CMAKE_CURRENT_SOURCE_DIR}/../front/tests/golden)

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
endif()
