add_library(mosaic_sema
    src/check/body.cpp
    src/check/bounds.cpp
    src/check/call.cpp
    src/check/closure.cpp
    src/check/coerce.cpp
    src/check/conform.cpp
    src/check/control.cpp
    src/check/coverage.cpp
    src/check/entry.cpp
    src/check/exhaustive.cpp
    src/check/expr.cpp
    src/check/format.cpp
    src/check/member.cpp
    src/check/name.cpp
    src/check/operator.cpp
    src/check/pattern.cpp
    src/def/builtin.cpp
    src/def/def.cpp
    src/module/cycles.cpp
    src/module/imports.cpp
    src/module/module.cpp
    src/package/lookup.cpp
    src/package/resolve.cpp
    src/report/report.cpp
    src/resolve/control.cpp
    src/resolve/expr.cpp
    src/resolve/item.cpp
    src/resolve/path.cpp
    src/resolve/pattern.cpp
    src/resolve/resolution.cpp
    src/resolve/stmt.cpp
    src/resolve/ty.cpp
    src/symbols/collect.cpp
    src/symbols/extend.cpp
    src/types/collect.cpp
    src/types/collect_builtins.cpp
    src/types/bitfield.cpp
    src/types/const_eval.cpp
    src/types/export.cpp
    src/types/finalize.cpp
    src/types/infer.cpp
    src/types/lower.cpp
    src/types/member_attrs.cpp
    src/types/prelude.cpp
    src/types/print.cpp
    src/types/repr.cpp
    src/types/state.cpp
    src/types/subst.cpp
    src/types/table.cpp
    src/types/variant.cpp
)
add_library(mosaic::sema ALIAS mosaic_sema)
target_include_directories(mosaic_sema PUBLIC src)
target_link_libraries(mosaic_sema PUBLIC mosaic::front)
mosaic_target_warnings(mosaic_sema)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_sema_tests
        tests/check_bitfield.cpp
        tests/check_bytes.cpp
        tests/check_closures.cpp
        tests/check_control.cpp
        tests/check_distinct.cpp
        tests/check_enum_repr.cpp
        tests/check_export.cpp
        tests/check_generics.cpp
        tests/check_index.cpp
        tests/check_infer.cpp
        tests/check_items.cpp
        tests/check_match.cpp
        tests/check_ops.cpp
        tests/check_programs.cpp
        tests/check_repr.cpp
        tests/imports.cpp
        tests/items.cpp
        tests/names.cpp
        tests/patterns.cpp
        tests/programs.cpp
        tests/type_table.cpp
    )
    target_link_libraries(mosaic_sema_tests PRIVATE mosaic::sema)

    add_executable(mosaic_sema_golden tests/golden_runner.cpp)
    mosaic_target_warnings(mosaic_sema_golden)
    target_link_libraries(mosaic_sema_golden PRIVATE mosaic::sema)

    file(GLOB golden_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/golden/*.mos)
    foreach(golden_source IN LISTS golden_sources)
        get_filename_component(golden_name ${golden_source} NAME_WE)
        add_test(NAME golden.sema.${golden_name} COMMAND mosaic_sema_golden ${golden_source})
    endforeach()
endif()
