add_library(mosaic_sema
    src/check/body/body.cpp
    src/check/body/control.cpp
    src/check/body/iterate.cpp
    src/check/body/entry.cpp
    src/check/expr/arena.cpp
    src/check/expr/bounds.cpp
    src/check/expr/call.cpp
    src/check/expr/closure.cpp
    src/check/expr/coerce.cpp
    src/check/expr/conform.cpp
    src/check/expr/default.cpp
    src/check/expr/expr.cpp
    src/check/expr/format.cpp
    src/check/expr/intrinsic.cpp
    src/check/expr/member.cpp
    src/check/expr/name.cpp
    src/check/expr/operator.cpp
    src/check/expr/std_format.cpp
    src/check/expr/view.cpp
    src/check/pattern/coverage.cpp
    src/check/pattern/exhaustive.cpp
    src/check/pattern/pattern.cpp
    src/check/type_paths.cpp
    src/def/builtin.cpp
    src/def/def.cpp
    src/module/cycles.cpp
    src/module/imports.cpp
    src/module/module.cpp
    src/package/lookup.cpp
    src/package/resolve.cpp
    src/report/report.cpp
    src/resolve/body/control.cpp
    src/resolve/body/expr.cpp
    src/resolve/body/path.cpp
    src/resolve/body/pattern.cpp
    src/resolve/body/stmt.cpp
    src/resolve/body/ty.cpp
    src/resolve/item/item.cpp
    src/resolve/resolution.cpp
    src/symbols/collect.cpp
    src/symbols/extend.cpp
    src/types/abi/export.cpp
    src/types/adt/bitfield.cpp
    src/types/adt/arena.cpp
    src/types/adt/borrow_signature.cpp
    src/types/adt/copy.cpp
    src/types/adt/detached.cpp
    src/types/adt/linear.cpp
    src/types/adt/member_attrs.cpp
    src/types/adt/repr.cpp
    src/types/adt/state.cpp
    src/types/adt/variant.cpp
    src/types/collect/collect.cpp
    src/types/collect/collect_builtins.cpp
    src/types/core/bounds.cpp
    src/types/core/prelude.cpp
    src/types/core/table.cpp
    src/types/lower/const_eval.cpp
    src/types/lower/finalize.cpp
    src/types/lower/infer.cpp
    src/types/lower/lower.cpp
    src/types/lower/subst.cpp
    src/types/print/print.cpp
)
add_library(mosaic::sema ALIAS mosaic_sema)
target_include_directories(mosaic_sema PUBLIC src)
target_link_libraries(mosaic_sema PUBLIC mosaic::front)
mosaic_target_warnings(mosaic_sema)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_sema_tests
        tests/check_bitfield.cpp
        tests/check_bytes.cpp
        tests/check_c_string.cpp
        tests/check_closures.cpp
        tests/check_const_eval.cpp
        tests/check_control.cpp
        tests/check_attributes.cpp
        tests/check_distinct.cpp
        tests/check_detached.cpp
        tests/check_enum_repr.cpp
        tests/check_export.cpp
        tests/check_generics.cpp
        tests/check_index.cpp
        tests/check_infer.cpp
        tests/check_arena.cpp
        tests/check_borrow_signature.cpp
        tests/check_linear.cpp
        tests/check_items.cpp
        tests/check_match.cpp
        tests/check_tuples.cpp
        tests/check_ops.cpp
        tests/check_programs.cpp
        tests/check_repr.cpp
        tests/imports.cpp
        tests/items.cpp
        tests/names.cpp
        tests/patterns.cpp
        tests/programs.cpp
        tests/type_table.cpp
        tests/parallel.cpp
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
