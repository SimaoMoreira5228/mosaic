cmake_minimum_required(VERSION 3.25)

if(NOT MOSAIC)
    message(FATAL_ERROR "MOSAIC is required")
endif()
if(NOT WORK_DIR)
    message(FATAL_ERROR "WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${WORK_DIR}")

set(source "${WORK_DIR}/bad.mos")
file(WRITE "${source}" "fn flag() -> i32 {\n    return true;\n}\n")
file(SHA256 "${source}" source_before)

set(c_source "${WORK_DIR}/sample.c")
file(
    WRITE "${c_source}"
    [=[
#include <stdlib.h>

int simple(int value) {
    void* memory = malloc(sizeof(int));
    free(memory);
    return value + 1;
}
]=]
)

set(symbol_source "${WORK_DIR}/symbol.mos")
file(
    WRITE "${symbol_source}"
    [=[
module symbols;

struct Point {
    x: i32;
    y: i32;
}

fn answer(value: i32) -> i32 {
    let point = Point { x: value, y: 1 };
    return point.x + point.y;
}
]=]
)

set(trust_source "${WORK_DIR}/trust.mos")
file(
    WRITE "${trust_source}"
    [=[
module trust;

import c "stdlib.h" as libc;

fn alloc(value: i32) -> raw<i32> {
    let pointer = unsafe { libc.malloc(4 as c_ulong) } as raw<i32>;
    unsafe { ptr_write(pointer, value); }
    unsafe { libc.free(pointer as raw<void>); }
    return pointer;
}
]=]
)

function(escape_json value out)
    string(REPLACE "\\" "\\\\" escaped "${value}")
    string(REPLACE "\"" "\\\"" escaped "${escaped}")
    set(${out} "${escaped}" PARENT_SCOPE)
endfunction()

function(expect_contains haystack needle)
    string(FIND "${haystack}" "${needle}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "missing ${needle} in mosaic mcp output:\n${haystack}")
    endif()
endfunction()

escape_json("${source}" escaped_source)
escape_json("${c_source}" escaped_c_source)
escape_json("${symbol_source}" escaped_symbol_source)
escape_json("${trust_source}" escaped_trust_source)

set(initialize [=[{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"driver-test","version":"1"}}}]=])
set(initialized [=[{"jsonrpc":"2.0","method":"notifications/initialized"}]=])
set(list_tools [=[{"jsonrpc":"2.0","id":2,"method":"tools/list"}]=])
set(check_call "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"check\",\"arguments\":{\"paths\":[\"${escaped_source}\"]}}}")
set(explain_call [=[{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"explain","arguments":{"code":"E-CLEANUP-PENDING-MOVE"}}}]=])
set(unknown_call [=[{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"delete_everything","arguments":{}}}]=])
set(c_analyze_call "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\",\"params\":{\"name\":\"c_analyze\",\"arguments\":{\"paths\":[\"${escaped_c_source}\"]}}}")
set(symbol_call "{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\",\"params\":{\"name\":\"symbol\",\"arguments\":{\"paths\":[\"${escaped_symbol_source}\"],\"query\":\"answer\"}}}")
set(trust_call "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\",\"params\":{\"name\":\"trust_report\",\"arguments\":{\"paths\":[\"${escaped_trust_source}\"]}}}")
set(ping [=[{"jsonrpc":"2.0","id":7,"method":"ping"}]=])

set(input "{\"jsonrpc\":\n")
string(APPEND input "${initialize}\n")
string(APPEND input "${initialized}\n")
string(APPEND input "   \n")
string(APPEND input "${list_tools}\n")
string(APPEND input "${check_call}\n")
string(APPEND input "${explain_call}\n")
string(APPEND input "${unknown_call}\n")
string(APPEND input "${c_analyze_call}\n")
string(APPEND input "${ping}\n")
string(APPEND input "${symbol_call}\n")
string(APPEND input "${trust_call}\n")

file(WRITE "${WORK_DIR}/input.ndjson" "${input}")

execute_process(
    COMMAND "${MOSAIC}" mcp
    INPUT_FILE "${WORK_DIR}/input.ndjson"
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error_output
    RESULT_VARIABLE result
    TIMEOUT 120
)

if(NOT result EQUAL 0)
    message(FATAL_ERROR "mosaic mcp exited with ${result}\nstderr:\n${error_output}")
endif()

file(SHA256 "${source}" source_after)
if(NOT source_before STREQUAL source_after)
    message(FATAL_ERROR "mosaic mcp modified ${source}")
endif()

foreach(needle IN ITEMS
    "\"code\":-32700"
    "\"id\":1"
    "\"protocolVersion\":\"2025-06-18\""
    "\"capabilities\":{\"tools\":"
    "\"serverInfo\":{\"name\":\"mosaic\",\"version\":"
    "\"id\":2"
    "\"name\":\"check\""
    "\"name\":\"explain\""
    "\"name\":\"c_analyze\""
    "\"name\":\"symbol\""
    "\"name\":\"trust_report\""
    "\"required\":[\"query\",\"paths\"]"
    "\"id\":3"
    "E-TYPE-MISMATCH"
    "\"id\":4"
    "E-CLEANUP-PENDING-MOVE"
    "Accepted:"
    "\"id\":5"
    "\"code\":-32602"
    "unknown tool"
    "\"id\":6"
    "functions"
    "\"id\":7"
    "\"id\":8"
    "\\\"name\\\":\\\"answer\\\""
    "\"id\":9"
    "\\\"path\\\":\\\"trust\\\""
    "\\\"trust\\\":\\\"strict\\\""
    "\\\"unsafe_blocks\\\":3"
    "c-call:malloc"
    "unsafe-blocks=3"
    "module trust [strict]"
)
    expect_contains("${output}" "${needle}")
endforeach()

expect_contains("${output}" "\"isError\":true")
expect_contains("${output}" "E-TYPE-MISMATCH")

string(FIND "${output}" "\"id\":7,\"result\":{}" ping_position)
if(ping_position EQUAL -1)
    message(FATAL_ERROR "ping did not return an empty result:\n${output}")
endif()
