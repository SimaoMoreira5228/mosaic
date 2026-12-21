cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR CC_LIST)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "view_parts.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/main.mos" [=[
module main;

import std.core.bytes;
import std.core.option;
import std.core.str;

fn main() {
    var data: u8[5] = [104, 101, 108, 108, 111];

    let text = unsafe { string_view.from_parts(&raw mut data[0], 5) };
    print(text);
    print(text.len());

    let bytes = unsafe { byte_view.from_parts(&raw mut data[0], 5) };
    print(bytes.len());
    print(bytes[1]);

    match bytes.as_str() {
        Some(view) => { print(view); }
        None => { print(0); }
    }
}
]=])

set(expected "hello\n5\n5\n101\nhello\n")

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env MOSAIC_CACHE=off "${MOSAIC}" run main.mos
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE interp_out
    ERROR_VARIABLE interp_err
    RESULT_VARIABLE interp_code
)
if(NOT interp_code EQUAL 0)
    message(FATAL_ERROR "the interpreted view program failed: ${interp_err}")
endif()
if(NOT interp_out STREQUAL expected)
    message(FATAL_ERROR "the interpreted view program printed\n${interp_out}\nexpected\n${expected}")
endif()

string(REPLACE "," ";" compilers "${CC_LIST}")
foreach(compiler IN LISTS compilers)
    foreach(optimization IN ITEMS -O0 -O2)
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env MOSAIC_CACHE=off
                "${MOSAIC}" run --via-c --cc "${compiler}" --cflag "${optimization}" main.mos
            WORKING_DIRECTORY "${WORK_DIR}"
            OUTPUT_VARIABLE c_out
            ERROR_VARIABLE c_err
            RESULT_VARIABLE c_code
        )
        if(NOT c_code EQUAL 0)
            message(FATAL_ERROR "${compiler} ${optimization} run failed: ${c_err}")
        endif()
        if(NOT c_out STREQUAL interp_out)
            message(FATAL_ERROR "${compiler} ${optimization} output differs\n--- interpreter\n${interp_out}\n--- c\n${c_out}")
        endif()
    endforeach()
endforeach()
