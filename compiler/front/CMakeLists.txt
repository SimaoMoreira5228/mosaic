add_library(mosaic_front
    src/ast/codec/decode.cpp
    src/ast/codec/encode.cpp
    src/ast/dump/dump.cpp
    src/ast/dump/dump_expr.cpp
    src/ast/dump/dump_item.cpp
    src/lexer/lexer.cpp
    src/lexer/token.cpp
    src/literal/number.cpp
    src/literal/text.cpp
    src/parser/expr/expr.cpp
    src/parser/expr/literal.cpp
    src/parser/expr/tuple.cpp
    src/parser/item/function.cpp
    src/parser/item/item.cpp
    src/parser/item/module.cpp
    src/parser/parser.cpp
    src/parser/stmt/control.cpp
    src/parser/stmt/stmt.cpp
    src/parser/type/pattern.cpp
    src/parser/type/ty.cpp
)
add_library(mosaic::front ALIAS mosaic_front)
target_include_directories(mosaic_front PUBLIC src)
target_link_libraries(mosaic_front PUBLIC mosaic::base)
mosaic_target_warnings(mosaic_front)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_front_tests
        tests/ast.cpp
        tests/ast_codec.cpp
        tests/dump_depth.cpp
        tests/lexer.cpp
        tests/literal.cpp
        tests/parser_exprs.cpp
        tests/parser_items.cpp
        tests/parser_programs.cpp
        tests/parser_recovery.cpp
        tests/parser_stmts.cpp
        tests/parser_types.cpp
    )
    target_link_libraries(mosaic_front_tests PRIVATE mosaic::front)

    add_executable(mosaic_front_golden tests/golden_runner.cpp)
    mosaic_target_warnings(mosaic_front_golden)
    target_link_libraries(mosaic_front_golden PRIVATE mosaic::front)

    file(GLOB golden_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/golden/*.mos)
    foreach(golden_source IN LISTS golden_sources)
        get_filename_component(golden_name ${golden_source} NAME_WE)
        add_test(NAME golden.front.${golden_name} COMMAND mosaic_front_golden ${golden_source})
    endforeach()
endif()
