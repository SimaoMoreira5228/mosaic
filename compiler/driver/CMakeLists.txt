add_executable(mosaic src/main.cpp)
target_link_libraries(mosaic PRIVATE mosaic::front mosaic::sema)
mosaic_target_warnings(mosaic)
