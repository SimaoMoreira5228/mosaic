cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "c_units.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")

file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"c_units_probe\"\n")
file(WRITE "${WORK_DIR}/src/util.mos" [=[
module util;

pub fn first() -> i32 {
    return helper_one() + helper_two();
}

pub fn helper_one() -> i32 {
    return 1;
}

pub fn helper_two() -> i32 {
    return 2;
}

pub fn third() -> i32 {
    return 3;
}
]=])
file(WRITE "${WORK_DIR}/src/main.mos" [=[
module main;

import util;

fn main() {
    print(util.first() + util.third());
}
]=])

function(expect_c_units mode out_var)
    set(extra "")
    if(mode STREQUAL "batch")
        set(extra "--c-batch-size" "2")
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE=off"
            "${MOSAIC}" build --c-units "${mode}" ${extra} --timings
            -o "${WORK_DIR}/program-${mode}"
        WORKING_DIRECTORY "${WORK_DIR}"
        OUTPUT_VARIABLE build_out
        ERROR_VARIABLE build_err
        RESULT_VARIABLE build_code
    )
    if(NOT build_code EQUAL 0)
        message(FATAL_ERROR "build --c-units ${mode} failed: ${build_err}${build_out}")
    endif()
    if(NOT build_err MATCHES "c-units: ([0-9]+)")
        message(FATAL_ERROR "missing c-units timing for ${mode}:\n${build_err}")
    endif()
    set(${out_var} "${CMAKE_MATCH_1}" PARENT_SCOPE)

    execute_process(
        COMMAND "${WORK_DIR}/program-${mode}"
        OUTPUT_VARIABLE run_out
        RESULT_VARIABLE run_code
    )
    if(NOT run_code EQUAL 0 OR NOT run_out STREQUAL "6\n")
        message(FATAL_ERROR "${mode} output was '${run_out}' (${run_code})")
    endif()
endfunction()

expect_c_units(whole whole_units)
expect_c_units(function function_units)
expect_c_units(batch batch_units)

if(NOT whole_units EQUAL 1)
    message(FATAL_ERROR "whole mode emitted ${whole_units} C units, expected 1")
endif()
if(NOT function_units GREATER batch_units OR NOT batch_units GREATER whole_units)
    message(FATAL_ERROR
        "expected function > batch > whole C units, got ${function_units}/${batch_units}/${whole_units}")
endif()
