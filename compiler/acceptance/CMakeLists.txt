if(MOSAIC_BUILD_TESTS)
    set(acceptance_dir ${CMAKE_CURRENT_SOURCE_DIR})
    set(run_golden ${CMAKE_CURRENT_SOURCE_DIR}/../interp/tests/run_golden.cmake)
    set(sanitized_script ${CMAKE_CURRENT_SOURCE_DIR}/../cgen/tests/sanitized.cmake)
    set(c_warning_flags "--cflag -Wall --cflag -Wextra --cflag -Werror --cflag -pedantic")

    file(GLOB portable_programs CONFIGURE_DEPENDS ${acceptance_dir}/programs/*.mos)
    file(GLOB c_programs CONFIGURE_DEPENDS ${acceptance_dir}/c_programs/*.mos)
    file(GLOB reject_programs CONFIGURE_DEPENDS ${acceptance_dir}/reject/*.mos)
    file(GLOB known_gap_programs CONFIGURE_DEPENDS ${acceptance_dir}/known_gaps/*.mos)
    file(GLOB concurrency_programs CONFIGURE_DEPENDS ${acceptance_dir}/concurrency/*.mos)

    set(formattable_c_programs ${c_programs})
    list(FILTER formattable_c_programs EXCLUDE REGEX "callback_registry")

    add_test(NAME acceptance.fmt
        COMMAND mosaic fmt --check
            ${portable_programs} ${formattable_c_programs} ${reject_programs}
            ${known_gap_programs} ${concurrency_programs}
    )

    function(acceptance_add_run name program expected runner_args)
        add_test(NAME ${name}
            COMMAND ${CMAKE_COMMAND}
                -DRUNNER=$<TARGET_FILE:mosaic>
                "-DRUNNER_ARGS=${runner_args}"
                -DPROGRAM=${program}
                -DEXPECTED=${expected}
                -P ${run_golden}
        )
    endfunction()

    function(acceptance_add_via_c prefix program expected)
        get_filename_component(program_name ${program} NAME_WE)
        foreach(c_compiler IN ITEMS clang gcc tcc)
            find_program(c_compiler_path ${c_compiler})
            if(c_compiler_path)
                foreach(c_opt IN ITEMS O2)
                    acceptance_add_run(
                        ${prefix}.${c_compiler}.${c_opt}.${program_name}
                        ${program}
                        ${expected}
                        "run --via-c --cc ${c_compiler_path} --cflag -${c_opt} ${c_warning_flags}"
                    )
                endforeach()
            endif()
            unset(c_compiler_path CACHE)
        endforeach()
    endfunction()

    function(acceptance_add_sanitized program expected)
        get_filename_component(program_name ${program} NAME_WE)
        get_filename_component(program_dir ${program} DIRECTORY)
        file(GLOB program_c_sources ${program_dir}/include/*.c)
        find_program(sanitizer_cc gcc)
        if(sanitizer_cc)
            add_test(NAME acceptance.sanitized.${program_name}
                COMMAND ${CMAKE_COMMAND}
                    -DMOSAIC=$<TARGET_FILE:mosaic>
                    -DCC=${sanitizer_cc}
                    -DPROGRAM=${program}
                    -DEXPECTED=${expected}
                    -DINCLUDE_DIR=${program_dir}
                    "-DC_SOURCES=${program_c_sources}"
                    -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/sanitized/${program_name}
                    -P ${sanitized_script}
            )
        endif()
        unset(sanitizer_cc CACHE)
    endfunction()

    foreach(program IN LISTS portable_programs)
        get_filename_component(program_name ${program} NAME_WE)
        set(expected ${acceptance_dir}/programs/${program_name}.expected)
        acceptance_add_run(acceptance.interp.${program_name} ${program} ${expected} run)
        acceptance_add_via_c(acceptance.cgen ${program} ${expected})
        acceptance_add_sanitized(${program} ${expected})
    endforeach()

    add_test(NAME acceptance.verify_each.linear_if_let
        COMMAND $<TARGET_FILE:mosaic> check --verify-each
            ${acceptance_dir}/programs/linear_if_let.mos
    )

    add_test(NAME acceptance.verify_each.detached_values
        COMMAND $<TARGET_FILE:mosaic> check --verify-each
            ${acceptance_dir}/programs/detached_values.mos
    )

    function(concurrency_add_via_c prefix program expected)
        get_filename_component(program_name ${program} NAME_WE)
        foreach(c_compiler IN ITEMS clang gcc)
            find_program(c_compiler_path ${c_compiler})
            if(c_compiler_path)
                acceptance_add_run(
                    ${prefix}.${c_compiler}.${program_name}
                    ${program}
                    ${expected}
                    "run --via-c --cc ${c_compiler_path} --cflag -O2 ${c_warning_flags}"
                )
            endif()
            unset(c_compiler_path CACHE)
        endforeach()
    endfunction()

    foreach(program IN LISTS concurrency_programs)
        get_filename_component(program_name ${program} NAME_WE)
        set(expected ${acceptance_dir}/concurrency/${program_name}.expected)
        acceptance_add_run(acceptance.concurrency.interp.${program_name} ${program} ${expected} run)
        concurrency_add_via_c(acceptance.concurrency.cgen ${program} ${expected})

        find_program(concurrency_sanitizer_cc gcc)
        if(concurrency_sanitizer_cc)
            add_test(NAME acceptance.concurrency.sanitized.${program_name}
                COMMAND ${CMAKE_COMMAND}
                    -DMOSAIC=$<TARGET_FILE:mosaic>
                    -DCC=${concurrency_sanitizer_cc}
                    -DPROGRAM=${program}
                    -DEXPECTED=${expected}
                    -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/concurrency_sanitized/${program_name}
                    -P ${acceptance_dir}/concurrency_sanitized.cmake
            )
        endif()
        unset(concurrency_sanitizer_cc CACHE)

        add_test(NAME acceptance.concurrency.tsan.${program_name}
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DCOMPILERS=clang,gcc
                -DPROGRAM=${program}
                -DEXPECTED=${expected}
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/concurrency_tsan/${program_name}
                -P ${acceptance_dir}/concurrency_tsan.cmake
        )
    endforeach()

    add_test(NAME acceptance.verify_each.concurrency_thread_join
        COMMAND $<TARGET_FILE:mosaic> check --verify-each
            ${acceptance_dir}/concurrency/thread_join.mos
    )

    add_test(NAME acceptance.verify_each.concurrency_channel_roundtrip
        COMMAND $<TARGET_FILE:mosaic> check --verify-each
            ${acceptance_dir}/concurrency/channel_roundtrip.mos
    )

    foreach(program IN LISTS c_programs)
        get_filename_component(program_name ${program} NAME_WE)
        set(expected ${acceptance_dir}/c_programs/${program_name}.expected)
        acceptance_add_via_c(acceptance.cgen ${program} ${expected})

        acceptance_add_sanitized(${program} ${expected})
    endforeach()

    foreach(program IN LISTS reject_programs)
        get_filename_component(program_name ${program} NAME_WE)
        acceptance_add_run(
            acceptance.reject.${program_name}
            ${program}
            ${acceptance_dir}/reject/${program_name}.expected
            check
        )
    endforeach()

    foreach(program IN LISTS known_gap_programs)
        get_filename_component(program_name ${program} NAME_WE)
        set(expected ${acceptance_dir}/known_gaps/${program_name}.expected)
        if(program_name MATCHES "^reject_")
            acceptance_add_run(acceptance.known_gap.${program_name} ${program} ${expected} check)
        elseif(program_name MATCHES "^accept_via_c_")
            acceptance_add_run(
                acceptance.known_gap.${program_name}
                ${program}
                ${expected}
                "run --via-c"
            )
        else()
            acceptance_add_run(acceptance.known_gap.${program_name} ${program} ${expected} run)
        endif()
        set_tests_properties(acceptance.known_gap.${program_name} PROPERTIES WILL_FAIL TRUE)
    endforeach()
endif()
