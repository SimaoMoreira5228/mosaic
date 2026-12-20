add_library(mosaic_c_contract
    src/emit.cpp
    src/lexer.cpp
    src/model.cpp
    src/parser.cpp
    src/resolve.cpp
    src/validate.cpp
)
add_library(mosaic::c_contract ALIAS mosaic_c_contract)
target_include_directories(mosaic_c_contract PUBLIC src)
target_link_libraries(mosaic_c_contract PUBLIC mosaic::base)
mosaic_target_warnings(mosaic_c_contract)
