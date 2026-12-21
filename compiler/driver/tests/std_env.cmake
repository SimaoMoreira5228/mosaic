cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR CC_LIST)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "std_env.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"std_env\"\n")
file(WRITE "${WORK_DIR}/program.mos" [=[
module std_env;

import std.env;

fn main() {
    print(env.get(c"PATH").is_some());
    print(env.exists(c"PATH"));
    print(env.get(c"MOSAIC_STD_ENV_MISSING").is_none());
    print(env.exists(c"MOSAIC_STD_ENV_PROBE"));

    match env.get(c"MOSAIC_STD_ENV_PROBE") {
        Some(value) => { print(value.len()); }
        None => { print(0); }
    }
}
]=])

set(expected_out "true\ntrue\ntrue\ntrue\n11\n")

string(REPLACE "," ";" compilers "${CC_LIST}")
foreach(compiler IN LISTS compilers)
    foreach(optimization IN ITEMS -O0 -O2)
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env MOSAIC_CACHE=off MOSAIC_STD_ENV_PROBE=probe-value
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
