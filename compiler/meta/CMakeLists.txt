add_library(mosaic_meta
    src/expand.cpp
    src/eval.cpp
    src/calls.cpp
    src/materialize.cpp
    src/shape.cpp
    src/render.cpp
)
add_library(mosaic::meta ALIAS mosaic_meta)
target_include_directories(mosaic_meta PUBLIC src)
target_link_libraries(mosaic_meta PUBLIC mosaic::sema mosaic::front mosaic::interp)
mosaic_target_warnings(mosaic_meta)
if(NOT MSVC)
    target_compile_options(mosaic_meta PRIVATE -Wno-missing-field-initializers)
endif()
