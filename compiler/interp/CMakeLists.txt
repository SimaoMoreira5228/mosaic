add_library(mosaic_interp
    src/exec/arith.cpp
    src/exec/builtin.cpp
    src/exec/call.cpp
    src/exec/bitfield.cpp
    src/exec/cast.cpp
    src/exec/machine.cpp
    src/exec/operand.cpp
    src/exec/place.cpp
    src/exec/plan.cpp
    src/exec/report.cpp
    src/exec/rvalue.cpp
    src/exec/value.cpp
    src/exec/numeric.cpp
    src/memory/memory.cpp
    src/program/program.cpp
    src/types/layout.cpp
    src/types/store.cpp
)
add_library(mosaic::interp ALIAS mosaic_interp)
target_include_directories(mosaic_interp PUBLIC src)
target_link_libraries(mosaic_interp PUBLIC mosaic::mir)
mosaic_target_warnings(mosaic_interp)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_interp_tests
        tests/cleanup.cpp
        tests/closures.cpp
        tests/execute.cpp
        tests/numeric.cpp
        tests/traps.cpp
    )
    target_link_libraries(mosaic_interp_tests PRIVATE mosaic::interp mosaic::own)
endif()
