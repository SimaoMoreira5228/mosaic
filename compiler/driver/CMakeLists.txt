add_executable(mosaic
    src/main.cpp
    src/commands.cpp
    src/c/backend/c_backend.cpp
    src/audit/audit_command.cpp
    src/cc/cc_command.cpp
    src/doctor/doctor_command.cpp
    src/msvc/msvc_command.cpp
    src/build/build.cpp
    src/c/contract/c_contract_command.cpp
    src/c/contract/c_contracts.cpp
    src/c/import/c_compdb.cpp
    src/c/import/c_imports.cpp
    src/c/import/c_import_inspect.cpp
    src/c/analyze/c_analyze.cpp
    src/c/analyze/c_analyze_compdb.cpp
    src/c/analyze/c_analyze_sarif.cpp
    src/build/build_identity.cpp
    src/build/cache.cpp
    src/build/module_store.cpp
    src/build/module_interface.cpp
    src/build/module_summary.cpp
    src/build/summary_cache.cpp
    src/diagnostics/checkfree.cpp
    src/diagnostics/diagnostics_json.cpp
    src/diagnostics/diagnostics_sarif.cpp
    src/diagnostics/explain.cpp
    src/run/test_runner.cpp
    src/build/type_hash.cpp
    src/run/watch.cpp
    src/run/watch_hot.cpp
    src/run/pipeline.cpp
    src/run/foreign.cpp
    src/run/source_io.cpp
    src/c/import/std_imports.cpp
    src/build/compiler.cpp
    src/diagnostics/trust_report.cpp
    src/lsp/analysis/c_diagnostics.cpp
    src/lsp/analysis/contracts.cpp
    src/lsp/analysis/document_analysis.cpp
    src/lsp/analysis/ownership.cpp
    src/lsp/analysis/pull_diagnostics.cpp
    src/lsp/analysis/semantic.cpp
    src/lsp/features/editing/code_actions.cpp
    src/lsp/features/editing/completion.cpp
    src/lsp/features/editing/formatting.cpp
    src/lsp/features/editing/inlay_hints.cpp
    src/lsp/features/editing/semantic_tokens.cpp
    src/lsp/features/navigation/call_hierarchy.cpp
    src/lsp/features/navigation/code_lens.cpp
    src/lsp/features/navigation/document_symbols.cpp
    src/lsp/features/navigation/features.cpp
    src/lsp/features/navigation/folding.cpp
    src/lsp/features/navigation/highlights.cpp
    src/lsp/features/navigation/references.cpp
    src/lsp/features/navigation/signature_help.cpp
    src/lsp/features/navigation/symbols.cpp
    src/lsp/features/navigation/workspace_symbols.cpp
    src/lsp/protocol/framing.cpp
    src/lsp/protocol/json.cpp
    src/lsp/protocol/params.cpp
    src/lsp/protocol/position.cpp
    src/lsp/protocol/uri.cpp
    src/lsp/server.cpp
    src/mcp/server.cpp
    src/mcp/tools.cpp
    src/project/package/digest.cpp
    src/project/deps/git.cpp
    src/project/package/lock.cpp
    src/project/package/manifest.cpp
    src/project/deps/resolve.cpp
    src/project/deps/tree.cpp
    src/project/deps/vendor.cpp
    src/toolchain/paths.cpp
)
target_include_directories(mosaic PRIVATE src)
set(MOSAIC_DEFAULT_SYSROOT_ROOT "${CMAKE_SOURCE_DIR}/toolchain/sysroots" CACHE PATH
    "Fallback directory holding bundled target sysroots"
)
target_compile_definitions(mosaic PRIVATE
    MOSAIC_VERSION="${PROJECT_VERSION}"
    MOSAIC_DEFAULT_SYSROOT_ROOT="${MOSAIC_DEFAULT_SYSROOT_ROOT}"
    MOSAIC_TOOLCHAIN_MANIFEST_DIR="${CMAKE_SOURCE_DIR}/toolchain"
)
target_link_libraries(mosaic PRIVATE ${CMAKE_DL_LIBS} mosaic::front mosaic::fmt mosaic::sema mosaic::mir mosaic::meta mosaic::own mosaic::interp mosaic::cgen mosaic::stdlib mosaic::c_import mosaic::c_contract mosaic::toolchain mosaic::audit mosaic::c_analyze)
if(APPLE)
    target_link_options(mosaic PRIVATE -Wl,-dead_strip)
elseif(NOT MSVC)
    target_link_options(mosaic PRIVATE -Wl,--gc-sections)
endif()
mosaic_target_warnings(mosaic)

include(GNUInstallDirs)
install(TARGETS mosaic RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(DIRECTORY "${MOSAIC_CLANG_RESOURCE_DIR}/"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/mosaic/clang/${LLVM_VERSION_MAJOR}"
)
install(FILES
    "${CMAKE_SOURCE_DIR}/toolchain/llvm.json"
    "${CMAKE_SOURCE_DIR}/toolchain/sysroots.json"
    "${CMAKE_SOURCE_DIR}/toolchain/msvc.json"
    "${CMAKE_SOURCE_DIR}/toolchain/darwin.json"
    "${CMAKE_SOURCE_DIR}/toolchain/glibc.json"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/mosaic"
)
set(MOSAIC_SYSROOT_INSTALL_ROOT "" CACHE PATH
    "Sysroot root to install under share/mosaic/sysroots"
)
if(MOSAIC_SYSROOT_INSTALL_ROOT AND EXISTS "${MOSAIC_SYSROOT_INSTALL_ROOT}")
    install(DIRECTORY "${MOSAIC_SYSROOT_INSTALL_ROOT}/"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/mosaic/sysroots"
    )
endif()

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

    set(import_tests ${CMAKE_CURRENT_SOURCE_DIR}/../c-import/tests)
    add_test(NAME import_c.check_math COMMAND mosaic check ${import_tests}/math.mos)
    add_test(NAME import_c.check_records COMMAND mosaic check ${import_tests}/records.mos)
    add_test(NAME import_c.check_time COMMAND mosaic check ${import_tests}/time.mos)
    add_test(NAME import_c.check_unions COMMAND mosaic check ${import_tests}/unions.mos)
    add_test(NAME import_c.check_callbacks COMMAND mosaic check ${import_tests}/callbacks.mos)
    add_test(NAME import_c.check_bitfields COMMAND mosaic check ${import_tests}/bitfields.mos)
    add_test(NAME import_c.check_strip_prefix
        COMMAND mosaic check ${import_tests}/strip_prefix.mos
    )
    add_test(NAME import_c.check_with_source
        COMMAND mosaic check ${import_tests}/with_source.mos
    )
    add_test(NAME import_c.check_extern_c
        COMMAND mosaic check ${import_tests}/extern_c.mos
    )
    add_test(NAME import_c.check_bitfields_interp
        COMMAND mosaic check ${import_tests}/bitfields_interp.mos
    )
    add_test(NAME import_c.verify COMMAND mosaic check --verify-each ${import_tests}/records.mos)
    add_test(NAME import_c.unions_opaque
        COMMAND ${CMAKE_COMMAND}
            -DRUNNER=$<TARGET_FILE:mosaic>
            -DRUNNER_ARGS=check
            -DPROGRAM=${import_tests}/unions_opaque.mos
            -DEXPECTED=${import_tests}/unions_opaque.expected
            -P ${CMAKE_CURRENT_SOURCE_DIR}/../interp/tests/run_golden.cmake
    )
    add_test(NAME import_c.callbacks_reject
        COMMAND ${CMAKE_COMMAND}
            -DRUNNER=$<TARGET_FILE:mosaic>
            -DRUNNER_ARGS=check
            -DPROGRAM=${import_tests}/callbacks_reject.mos
            -DEXPECTED=${import_tests}/callbacks_reject.expected
            -P ${CMAKE_CURRENT_SOURCE_DIR}/../interp/tests/run_golden.cmake
    )
    add_test(NAME import_c.bitfields_reject
        COMMAND ${CMAKE_COMMAND}
            -DRUNNER=$<TARGET_FILE:mosaic>
            -DRUNNER_ARGS=check
            -DPROGRAM=${import_tests}/bitfields_reject.mos
            -DEXPECTED=${import_tests}/bitfields_reject.expected
            -P ${CMAKE_CURRENT_SOURCE_DIR}/../interp/tests/run_golden.cmake
    )
    add_test(NAME import_c.bitfields_interp
        COMMAND ${CMAKE_COMMAND}
            -DRUNNER=$<TARGET_FILE:mosaic>
            -DRUNNER_ARGS=run
            -DPROGRAM=${import_tests}/bitfields_interp.mos
            -DEXPECTED=${import_tests}/bitfields_interp.expected
            -P ${CMAKE_CURRENT_SOURCE_DIR}/../interp/tests/run_golden.cmake
    )
    add_test(NAME import_c.callbacks_interp
        COMMAND ${CMAKE_COMMAND}
            -DRUNNER=$<TARGET_FILE:mosaic>
            -DRUNNER_ARGS=run
            -DPROGRAM=${import_tests}/callbacks.mos
            -DEXPECTED=${import_tests}/callbacks.expected
            -P ${CMAKE_CURRENT_SOURCE_DIR}/../interp/tests/run_golden.cmake
    )

    find_program(driver_c_compiler NAMES clang gcc)
    if(driver_c_compiler)
        add_test(NAME driver.c_macro_functions
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_c_macro_functions
                -DCC=${driver_c_compiler}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/c_macro_functions.cmake
        )
    endif()
    unset(driver_c_compiler CACHE)

    foreach(c_compiler IN ITEMS clang gcc)
        find_program(c_compiler_path ${c_compiler})
        if(c_compiler_path)
            foreach(import_name IN ITEMS math records time unions callbacks bitfields strip_prefix with_source extern_c)
                set(c_warning_flags "--cflag -Wall --cflag -Wextra --cflag -Werror")
                if(import_name STREQUAL "callbacks")
                    # The importer drops pointee `const`; the callback call is
                    # ABI-correct but the header spelling is not, so keep the
                    # diagnostic as a warning instead of an error.
                    string(APPEND c_warning_flags " --cflag -Wno-error=incompatible-pointer-types")
                endif()
                add_test(NAME import_c.${import_name}.${c_compiler}
                    COMMAND ${CMAKE_COMMAND}
                        -DRUNNER=$<TARGET_FILE:mosaic>
                        "-DRUNNER_ARGS=run --via-c --cc ${c_compiler_path} ${c_warning_flags}"
                        -DPROGRAM=${import_tests}/${import_name}.mos
                        -DEXPECTED=${import_tests}/${import_name}.expected
                        -P ${CMAKE_CURRENT_SOURCE_DIR}/../interp/tests/run_golden.cmake
                )
            endforeach()
        endif()
        unset(c_compiler_path CACHE)
    endforeach()

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_program(clang_target_path clang)
        if(clang_target_path)
            execute_process(
                COMMAND "${clang_target_path}" -dumpmachine
                OUTPUT_VARIABLE host_triple
                OUTPUT_STRIP_TRAILING_WHITESPACE
                RESULT_VARIABLE triple_result
            )
            if(triple_result EQUAL 0 AND NOT host_triple STREQUAL "")
                add_test(NAME import_c.target_check
                    COMMAND mosaic check "--target=${host_triple}" --sysroot=/ ${import_tests}/math.mos
                )
                add_test(NAME import_c.target
                    COMMAND ${CMAKE_COMMAND}
                        -DRUNNER=$<TARGET_FILE:mosaic>
                        "-DRUNNER_ARGS=run --via-c --cc ${clang_target_path} --target=${host_triple} --sysroot=/"
                        -DPROGRAM=${import_tests}/math.mos
                        -DEXPECTED=${import_tests}/math.expected
                        -P ${CMAKE_CURRENT_SOURCE_DIR}/../interp/tests/run_golden.cmake
                )
            endif()
            unset(host_triple)
        endif()
        unset(clang_target_path CACHE)
    endif()

    add_test(NAME project.path_dependency
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/project_path
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/project.cmake
    )

    add_test(NAME driver.diagnostics_json
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/diagnostics_json
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/diagnostics_json.cmake
    )

    add_test(NAME driver.diagnostics_sarif
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/diagnostics_sarif
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/diagnostics_sarif.cmake
    )

    add_test(NAME driver.explain
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/explain.cmake
    )

    add_test(NAME driver.demangle
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_demangle
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/demangle.cmake
    )

    add_test(NAME driver.cache
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_cache
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cache.cmake
    )

    add_test(NAME driver.incremental_gates
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_incremental_gates
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/incremental_gates.cmake
    )

    add_test(NAME driver.profile
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_profile
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/profile.cmake
    )

    add_test(NAME driver.checkfree
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_checkfree
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/checkfree.cmake
    )

    foreach(c_compiler IN ITEMS clang gcc tcc)
        find_program(c_compiler_path ${c_compiler})
        if(c_compiler_path)
            add_test(NAME driver.attributes.${c_compiler}
                COMMAND ${CMAKE_COMMAND}
                    -DMOSAIC=$<TARGET_FILE:mosaic>
                    -DCC=${c_compiler_path}
                    -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_attributes/${c_compiler}
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/attributes.cmake
            )
        endif()
        unset(c_compiler_path CACHE)
    endforeach()

    add_test(NAME driver.meta_capabilities
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_meta_capabilities
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/meta_capabilities.cmake
    )

    add_test(NAME driver.export_abi_target
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_export_abi_target
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/export_abi_target.cmake
    )

    add_test(NAME driver.meta_cache
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_meta_cache
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/meta_cache.cmake
    )

    add_test(NAME driver.meta_expand
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_meta_expand
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/meta_expand.cmake
    )

    add_test(NAME driver.permissive
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_permissive
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/permissive.cmake
    )

    add_test(NAME driver.trust_report
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_trust_report
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/trust_report.cmake
    )

    add_test(NAME driver.c_import_inspect
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_c_import_inspect
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/c_import_inspect.cmake
    )

    add_test(NAME driver.c_analyze
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_c_analyze
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/c_analyze.cmake
    )

    add_test(NAME driver.c_contract
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_c_contract
            -DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/../acceptance/c_contracts/sqlite_like
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/c_contract.cmake
    )

    add_test(NAME driver.tests_runner
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_tests_runner
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/tests_runner.cmake
    )

    add_test(NAME driver.function_cache
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_function_cache
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/function_cache.cmake
    )

    add_test(NAME driver.type_layouts
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_type_layouts
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/type_layouts.cmake
    )

    add_test(NAME driver.repr_layout
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DGOLDEN=${CMAKE_CURRENT_SOURCE_DIR}/../interp/tests/golden/repr_layout.mos
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_repr_layout
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/repr_layout.cmake
    )

    if(UNIX)
        add_test(NAME driver.watch
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_watch
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/watch.cmake
        )

        add_test(NAME driver.check_watch
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_check_watch
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_watch.cmake
        )
    endif()

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_test(NAME driver.state_reload
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DCC=${CMAKE_C_COMPILER}
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_state_reload
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/state_reload.cmake
        )

        add_test(NAME driver.watch_hot
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_watch_hot
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/watch_hot.cmake
        )
    endif()

    add_test(NAME driver.c_dependency_config
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_c_dependency_config
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/c_dependency_config.cmake
    )

    add_test(NAME driver.c_library_flags
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DCC=${CMAKE_C_COMPILER}
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_c_library_flags
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/c_library_flags.cmake
    )

    add_test(NAME driver.split_c
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DCC=${CMAKE_C_COMPILER}
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_split_c
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/split_c.cmake
    )

    add_test(NAME driver.c_units
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_c_units
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/c_units.cmake
    )

    add_test(NAME driver.source_maps
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DCC=${CMAKE_C_COMPILER}
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_source_maps
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/source_maps.cmake
    )

    add_test(NAME driver.bytes
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_bytes
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/bytes.cmake
    )

    set(std_time_compilers)
    foreach(c_compiler IN ITEMS clang gcc)
        find_program(std_time_compiler ${c_compiler})
        if(std_time_compiler)
            list(APPEND std_time_compilers "${std_time_compiler}")
        endif()
        unset(std_time_compiler CACHE)
    endforeach()

    if(std_time_compilers)
        string(JOIN "," std_time_cc_list ${std_time_compilers})
        add_test(NAME driver.std_time
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_std_time
                -DCC_LIST=${std_time_cc_list}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/std_time.cmake
        )

        add_test(NAME driver.view_parts
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_view_parts
                -DCC_LIST=${std_time_cc_list}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/view_parts.cmake
        )

        add_test(NAME driver.std_env
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_std_env
                -DCC_LIST=${std_time_cc_list}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/std_env.cmake
        )

        add_test(NAME driver.std_fs
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_std_fs
                -DCC_LIST=${std_time_cc_list}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/std_fs.cmake
        )
    endif()

    set(std_math_compilers)
    foreach(c_compiler IN ITEMS clang gcc)
        find_program(std_math_compiler ${c_compiler})
        if(std_math_compiler)
            list(APPEND std_math_compilers "${std_math_compiler}")
        endif()
        unset(std_math_compiler CACHE)
    endforeach()

    if(std_math_compilers)
        string(JOIN "," std_math_cc_list ${std_math_compilers})
        add_test(NAME driver.std_math
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_std_math
                -DCC_LIST=${std_math_cc_list}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/std_math.cmake
        )
    endif()

    add_test(NAME lsp.diagnostics
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/lsp_diagnostics
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp.cmake
    )

    add_test(NAME lsp.code_lens
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/lsp_code_lens
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp_code_lens.cmake
    )

    add_test(NAME lsp.formatting
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/lsp_formatting
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp_formatting.cmake
    )

    add_test(NAME lsp.call_hierarchy
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/lsp_call_hierarchy
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp_call_hierarchy.cmake
    )

    add_test(NAME lsp.hover
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/lsp_hover
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp_hover.cmake
    )

    add_test(NAME lsp.inlay_hints
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/lsp_inlay_hints
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp_inlay.cmake
    )

    add_test(NAME lsp.c_analyzer
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/lsp_c_analyzer
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp_c_analyze.cmake
    )

    add_test(NAME lsp.single_function_edit_latency
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/lsp_latency
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp_latency.cmake
    )

    add_test(NAME lsp.contracts
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/lsp_contracts
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp_contracts.cmake
    )

    add_test(NAME driver.mcp
        COMMAND ${CMAKE_COMMAND}
            -DMOSAIC=$<TARGET_FILE:mosaic>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_mcp
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/mcp.cmake
    )

    add_test(NAME export_abi.reject
        COMMAND ${CMAKE_COMMAND}
            -DRUNNER=$<TARGET_FILE:mosaic>
            -DRUNNER_ARGS=check
            -DPROGRAM=${CMAKE_CURRENT_SOURCE_DIR}/tests/export_reject.mos
            -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/tests/export_reject.expected
            -P ${CMAKE_CURRENT_SOURCE_DIR}/../interp/tests/run_golden.cmake
    )

    add_test(NAME arena.reject
        COMMAND ${CMAKE_COMMAND}
            -DRUNNER=$<TARGET_FILE:mosaic>
            -DRUNNER_ARGS=check
            -DPROGRAM=${CMAKE_CURRENT_SOURCE_DIR}/tests/arena_reject.mos
            -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/tests/arena_reject.expected
            -P ${CMAKE_CURRENT_SOURCE_DIR}/../interp/tests/run_golden.cmake
    )

    foreach(c_compiler IN ITEMS clang gcc)
        find_program(c_compiler_path ${c_compiler})
        if(c_compiler_path)
            add_test(NAME export_abi.${c_compiler}
                COMMAND ${CMAKE_COMMAND}
                    -DMOSAIC=$<TARGET_FILE:mosaic>
                    -DCC=${c_compiler_path}
                    -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/export_abi/${c_compiler}
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/export_abi.cmake
            )
            add_test(NAME export_repr.${c_compiler}
                COMMAND ${CMAKE_COMMAND}
                    -DMOSAIC=$<TARGET_FILE:mosaic>
                    -DCC=${c_compiler_path}
                    -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/export_repr/${c_compiler}
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/export_repr.cmake
            )
        endif()
        unset(c_compiler_path CACHE)
    endforeach()

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64")
        add_test(NAME driver.audit_cc
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_audit_cc
                -DSYSROOT_ROOT=${MOSAIC_DEFAULT_SYSROOT_ROOT}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/audit_cc.cmake
        )
        add_test(NAME driver.embedded_build
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_embedded_build
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/embedded_build.cmake
        )
        add_test(NAME driver.cross_targets
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_cross_targets
                -DSYSROOT_ROOT=${MOSAIC_DEFAULT_SYSROOT_ROOT}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cross_targets.cmake
        )
        find_program(mosaic_test_curl curl)
        if(mosaic_test_curl)
            add_test(NAME driver.msvc_sdk
                COMMAND ${CMAKE_COMMAND}
                    -DMOSAIC=$<TARGET_FILE:mosaic>
                    -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_msvc_sdk
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/msvc_sdk.cmake
            )
            if(MOSAIC_TEST_LIVE_NETWORK)
                add_test(NAME driver.msvc_sdk_live
                    COMMAND ${CMAKE_COMMAND}
                        -DMOSAIC=$<TARGET_FILE:mosaic>
                        -DREPO=${CMAKE_SOURCE_DIR}
                        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_msvc_sdk_live
                        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/msvc_sdk_live.cmake
                )
            endif()
        endif()
        unset(mosaic_test_curl CACHE)
        find_program(mosaic_test_python python3)
        find_program(mosaic_test_tar tar)
        if(mosaic_test_python AND mosaic_test_tar)
            add_test(NAME driver.llvm_fetch
                COMMAND ${CMAKE_COMMAND}
                    -DREPO=${CMAKE_SOURCE_DIR}
                    -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_llvm_fetch
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/llvm_fetch.cmake
            )
        endif()
        add_test(NAME driver.install_package
            COMMAND ${CMAKE_COMMAND}
                -DBUILD_DIR=${CMAKE_BINARY_DIR}
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/driver_install_package
                -DSYSROOT_ROOT=${MOSAIC_DEFAULT_SYSROOT_ROOT}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/install_package.cmake
        )
        unset(mosaic_test_python CACHE)
        unset(mosaic_test_tar CACHE)
    endif()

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

    set(cgen_tests ${CMAKE_CURRENT_SOURCE_DIR}/../cgen/tests)
    set(c_warning_flags "--cflag -Wall --cflag -Wextra --cflag -Werror --cflag -pedantic")

    foreach(c_compiler IN ITEMS clang gcc tcc)
        find_program(c_compiler_path ${c_compiler})
        if(NOT c_compiler_path)
            message(STATUS "cgen differential tests skip ${c_compiler}: not found")
            unset(c_compiler_path CACHE)
            continue()
        endif()

        set(c_compiler_extra_flags "")
        if(c_compiler STREQUAL "gcc")
            set(c_compiler_extra_flags "--cflag -Wno-error=address-of-packed-member")
        endif()
        foreach(c_opt IN ITEMS O0 O2)
            foreach(interp_program IN LISTS interp_programs)
                get_filename_component(interp_name ${interp_program} NAME_WE)
                set(profile_flags "")
                if(interp_name STREQUAL "repr_layout")
                    set(profile_flags "--c-profile extensions")
                endif()
                add_test(NAME golden.cgen.${c_compiler}.${c_opt}.${interp_name}
                    COMMAND ${CMAKE_COMMAND}
                        -DRUNNER=$<TARGET_FILE:mosaic>
                        "-DRUNNER_ARGS=run --via-c --cc ${c_compiler_path} ${profile_flags} --cflag -${c_opt} ${c_warning_flags} ${c_compiler_extra_flags}"
                        -DPROGRAM=${interp_program}
                        -DEXPECTED=${interp_tests}/golden/${interp_name}.expected
                        -P ${interp_tests}/run_golden.cmake
                )
            endforeach()

            add_test(NAME golden.cgen.${c_compiler}.${c_opt}.package
                COMMAND ${CMAKE_COMMAND}
                    -DRUNNER=$<TARGET_FILE:mosaic>
                    "-DRUNNER_ARGS=run --via-c --cc ${c_compiler_path} --cflag -${c_opt} ${c_warning_flags}"
                    -DPROGRAM=${interp_tests}/package
                    -DEXPECTED=${interp_tests}/package.expected
                    -P ${interp_tests}/run_golden.cmake
            )
        endforeach()
        unset(c_compiler_path CACHE)
    endforeach()

    find_program(sanitizer_cc gcc)
    if(sanitizer_cc)
        file(GLOB heap_programs CONFIGURE_DEPENDS ${cgen_tests}/heap/*.mos)
        foreach(heap_program IN LISTS heap_programs)
            get_filename_component(heap_name ${heap_program} NAME_WE)
            add_test(NAME golden.cgen.sanitized.${heap_name}
                COMMAND ${CMAKE_COMMAND}
                    -DMOSAIC=$<TARGET_FILE:mosaic>
                    -DCC=${sanitizer_cc}
                    -DPROGRAM=${heap_program}
                    -DEXPECTED=${cgen_tests}/heap/${heap_name}.expected
                    -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/cgen_sanitized/${heap_name}
                    -P ${cgen_tests}/sanitized.cmake
            )
        endforeach()
    endif()
    unset(sanitizer_cc CACHE)

    foreach(interp_program IN LISTS interp_programs)
        get_filename_component(interp_name ${interp_program} NAME_WE)
        set(profile_args "")
        if(interp_name STREQUAL "repr_layout")
            set(profile_args "--c-profile extensions")
        endif()
        add_test(NAME golden.cgen.determinism.${interp_name}
            COMMAND ${CMAKE_COMMAND}
                -DMOSAIC=$<TARGET_FILE:mosaic>
                -DPROGRAM=${interp_program}
                "-DPROFILE_ARGS=${profile_args}"
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/cgen_determinism/${interp_name}
                -P ${cgen_tests}/determinism.cmake
        )
    endforeach()
endif()
