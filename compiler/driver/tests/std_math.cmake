cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR CC_LIST)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "std_math.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"std_math\"\n")
file(WRITE "${WORK_DIR}/program.mos" [=[
module std_math;

import std.math;

fn close(actual: f64, expected: f64) -> bool {
    let diff = actual - expected;
    if diff < 0.0 {
        return -diff <= 1e-9;
    }
    return diff <= 1e-9;
}

fn main() {
    print(close(math.sin(0.0), 0.0));
    print(close(math.cos(0.0), 1.0));
    print(close(math.log(1.0), 0.0));
    print(close(math.pow_f64(2.0, 10.0), 1024.0));
    print(close(math.atan2(1.0, 1.0) - math.PI / 4.0, 0.0));
    print(close(math.fmod(7.5, 2.0), 1.5));
    print(close(math.hypot(3.0, 4.0), 5.0));
}
]=])

set(expected_out "true\ntrue\ntrue\ntrue\ntrue\ntrue\ntrue\n")

string(REPLACE "," ";" compilers "${CC_LIST}")
foreach(compiler IN LISTS compilers)
    foreach(optimization IN ITEMS -O0 -O2)
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env MOSAIC_CACHE=off
                "${MOSAIC}" run --via-c --cc "${compiler}" --cflag "${optimization}" program.mos
            WORKING_DIRECTORY "${WORK_DIR}"
            OUTPUT_VARIABLE actual_out
            ERROR_VARIABLE actual_err
            RESULT_VARIABLE actual_code
        )
        if(NOT actual_code EQUAL 0)
            message(FATAL_ERROR "${compiler} ${optimization} run failed: ${actual_err}")
        endif()
        if(NOT actual_out STREQUAL expected_out)
            message(FATAL_ERROR "${compiler} ${optimization} output differs\n--- expected\n${expected_out}\n--- actual\n${actual_out}")
        endif()
    endforeach()
endforeach()
