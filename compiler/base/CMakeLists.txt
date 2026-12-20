add_library(mosaic_base
    src/diagnostics.cpp
    src/interner.cpp
    src/sha256.cpp
    src/source_map.cpp
    src/target.cpp
    src/utf8.cpp
)
add_library(mosaic::base ALIAS mosaic_base)
target_include_directories(mosaic_base PUBLIC src)
target_compile_features(mosaic_base PUBLIC cxx_std_23)
mosaic_target_warnings(mosaic_base)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_base_tests
        tests/diagnostics.cpp
        tests/interner.cpp
        tests/source_map.cpp
        tests/target.cpp
        tests/utf8.cpp
    )
    target_link_libraries(mosaic_base_tests PRIVATE mosaic::base)
endif()
