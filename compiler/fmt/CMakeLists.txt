add_library(mosaic_fmt
    src/comments/cursor.cpp
    src/comments/trivia.cpp
    src/doc/doc.cpp
    src/doc/layout.cpp
    src/format.cpp
    src/print/chain.cpp
    src/print/control.cpp
    src/print/expr.cpp
    src/print/item.cpp
    src/print/members.cpp
    src/print/module.cpp
    src/print/pattern.cpp
    src/print/stmt.cpp
    src/print/ty.cpp
    src/verify/tokens.cpp
)
add_library(mosaic::fmt ALIAS mosaic_fmt)
target_include_directories(mosaic_fmt PUBLIC src)
target_link_libraries(mosaic_fmt PUBLIC mosaic::front)
mosaic_target_warnings(mosaic_fmt)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_fmt_tests
        tests/comments.cpp
        tests/doc.cpp
        tests/format.cpp
        tests/idempotency.cpp
        tests/long_lines.cpp
        tests/preservation.cpp
        tests/stress.cpp
        tests/tokens.cpp
    )
    target_link_libraries(mosaic_fmt_tests PRIVATE mosaic::fmt)
    target_compile_definitions(mosaic_fmt_tests PRIVATE
        MOSAIC_FMT_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden"
        MOSAIC_FRONT_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../front/tests/golden"
    )

    add_executable(mosaic_fmt_golden tests/golden_runner.cpp)
    mosaic_target_warnings(mosaic_fmt_golden)
    target_link_libraries(mosaic_fmt_golden PRIVATE mosaic::fmt)

    file(GLOB golden_inputs CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/golden/*/input.mos)
    foreach(golden_input IN LISTS golden_inputs)
        get_filename_component(golden_dir ${golden_input} DIRECTORY)
        get_filename_component(golden_name ${golden_dir} NAME)
        add_test(NAME golden.fmt.${golden_name} COMMAND mosaic_fmt_golden ${golden_dir})
    endforeach()
endif()
