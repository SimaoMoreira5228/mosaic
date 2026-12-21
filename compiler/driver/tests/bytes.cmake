cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "bytes.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/main.mos" [=[
module main;

import std.core.bytes;
import std.core.option;

fn main() {
    let message = "mosaic";
    let bytes = message.as_bytes();

    print(bytes.len());
    bytes.each_byte() { print(it); };

    let view = bytes.as_str().unwrap();
    print(view.len());
    print(view[5]);
}
]=])

execute_process(
    COMMAND "${MOSAIC}" run "${WORK_DIR}/main.mos"
    OUTPUT_VARIABLE actual_out
    ERROR_VARIABLE actual_err
    RESULT_VARIABLE actual_code
)
if(NOT actual_code EQUAL 0)
    message(FATAL_ERROR "the byte program exited with ${actual_code}: ${actual_err}")
endif()

set(expected "6\n109\n111\n115\n97\n105\n99\n6\n99\n")
if(NOT actual_out STREQUAL expected)
    message(FATAL_ERROR "the byte program printed\n${actual_out}\nexpected\n${expected}")
endif()
