add_library(mosaic_sema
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
)
add_library(mosaic::sema ALIAS mosaic_sema)
target_include_directories(mosaic_sema PUBLIC src)
target_link_libraries(mosaic_sema PUBLIC mosaic::front)
mosaic_target_warnings(mosaic_sema)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_sema_tests
        tests/imports.cpp
        tests/items.cpp
        tests/names.cpp
        tests/patterns.cpp
        tests/programs.cpp
    )
    target_link_libraries(mosaic_sema_tests PRIVATE mosaic::sema)
endif()
