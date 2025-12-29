add_library(mosaic_front
    src/lexer/lexer.cpp
    src/lexer/token.cpp
)
add_library(mosaic::front ALIAS mosaic_front)
target_include_directories(mosaic_front PUBLIC src)
target_link_libraries(mosaic_front PUBLIC mosaic::base)
mosaic_target_warnings(mosaic_front)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_front_tests
        tests/lexer.cpp
    )
    target_link_libraries(mosaic_front_tests PRIVATE mosaic::front)
endif()
