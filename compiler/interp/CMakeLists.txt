add_library(mosaic_interp
    src/exec/arithmetic/arith.cpp
    src/exec/arithmetic/numeric.cpp
    src/exec/arithmetic/operand.cpp
    src/exec/call/builtin.cpp
    src/exec/call/callback.cpp
    src/exec/call/call.cpp
    src/exec/call/foreign.cpp
    src/exec/place/bitfield.cpp
    src/exec/place/cast.cpp
    src/exec/place/channel.cpp
    src/exec/place/thread.cpp
    src/exec/place/place.cpp
    src/exec/place/rvalue.cpp
    src/exec/place/value.cpp
    src/exec/machine.cpp
    src/exec/plan.cpp
    src/exec/report.cpp
    src/exec/runtime.cpp
    src/memory/memory.cpp
    src/program/program.cpp
    src/types/drop.cpp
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
