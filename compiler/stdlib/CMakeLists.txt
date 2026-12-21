set(std_root ${CMAKE_SOURCE_DIR}/std)
set(std_embedded ${CMAKE_CURRENT_BINARY_DIR}/embedded.cpp)

file(GLOB_RECURSE std_sources CONFIGURE_DEPENDS ${std_root}/*.mos)
file(GLOB_RECURSE std_support CONFIGURE_DEPENDS ${std_root}/support/*)

add_custom_command(
    OUTPUT ${std_embedded}
    COMMAND ${CMAKE_COMMAND}
        -DSTD_DIR=${std_root}
        -DOUTPUT=${std_embedded}
        -P ${CMAKE_SOURCE_DIR}/cmake/EmbedStd.cmake
    DEPENDS ${std_sources} ${std_support} ${CMAKE_SOURCE_DIR}/cmake/EmbedStd.cmake
    VERBATIM
)

add_library(mosaic_stdlib src/stdlib.cpp ${std_embedded})
add_library(mosaic::stdlib ALIAS mosaic_stdlib)
target_include_directories(mosaic_stdlib PUBLIC src)
target_compile_features(mosaic_stdlib PUBLIC cxx_std_23)
mosaic_target_warnings(mosaic_stdlib)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_stdlib_tests tests/embedded.cpp)
    target_link_libraries(mosaic_stdlib_tests PRIVATE mosaic::stdlib mosaic::front mosaic::fmt)

    set(selftests ${CMAKE_CURRENT_SOURCE_DIR}/tests/selftest)
    set(run_golden ${CMAKE_CURRENT_SOURCE_DIR}/../interp/tests/run_golden.cmake)
    file(GLOB selftest_programs CONFIGURE_DEPENDS ${selftests}/*.mos)

    add_test(NAME golden.std.fmt_check
        COMMAND $<TARGET_FILE:mosaic> fmt --check ${std_sources} ${selftest_programs}
    )

    add_test(NAME std.import.unknown_module
        COMMAND $<TARGET_FILE:mosaic> check ${CMAKE_CURRENT_SOURCE_DIR}/tests/unknown_import.mos
    )
    set_tests_properties(std.import.unknown_module PROPERTIES WILL_FAIL TRUE)

    add_test(NAME std.import.methods_need_their_module
        COMMAND $<TARGET_FILE:mosaic> check ${CMAKE_CURRENT_SOURCE_DIR}/tests/missing_import.mos
    )
    set_tests_properties(std.import.methods_need_their_module PROPERTIES WILL_FAIL TRUE)

    foreach(selftest_program IN LISTS selftest_programs)
        get_filename_component(selftest_name ${selftest_program} NAME_WE)
        add_test(NAME std.selftest.interp.${selftest_name}
            COMMAND ${CMAKE_COMMAND}
                -DRUNNER=$<TARGET_FILE:mosaic>
                -DRUNNER_ARGS=run
                -DPROGRAM=${selftest_program}
                -DEXPECTED=${selftests}/ok.expected
                -P ${run_golden}
        )

        foreach(c_compiler IN ITEMS clang gcc)
            find_program(c_compiler_path ${c_compiler})
            if(c_compiler_path)
                add_test(NAME std.selftest.${c_compiler}.${selftest_name}
                    COMMAND ${CMAKE_COMMAND}
                        -DRUNNER=$<TARGET_FILE:mosaic>
                        "-DRUNNER_ARGS=run --via-c --cc ${c_compiler_path} --cflag -O2"
                        -DPROGRAM=${selftest_program}
                        -DEXPECTED=${selftests}/ok.expected
                        -P ${run_golden}
                )
            endif()
            unset(c_compiler_path CACHE)
        endforeach()
    endforeach()
endif()
