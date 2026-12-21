cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/lsp_support.cmake")

set(root "${WORK_DIR}/c_analyzer_project")
file(MAKE_DIRECTORY "${root}/src")
file(WRITE "${root}/mosaic.toml" [=[
[package]
name = "c_analyzer"
sources = ["src"]

[c.native]
headers = ["native.h"]
sources = ["native.c"]
include_dirs = ["."]
defines = ["VALUE=7"]
]=])
file(WRITE "${root}/native.h" "#define VALUE 7\nint native_answer(void);\n")
file(WRITE "${root}/native.c" [=[
#include <stdlib.h>
#include "native.h"

int leaky(int value) {
    int* pointer = malloc(sizeof(int));
    *pointer = value;
    return *pointer;
}

int configured(void) {
    return VALUE;
}
]=])
file(WRITE "${root}/src/main.mos" [=[
module main;

import c "native.h" as native;

fn main() -> i32 {
    return native.native_answer();
}
]=])
file(READ "${root}/src/main.mos" main_text)
set(main_uri "file://${root}/src/main.mos")
set(native_c_uri "file://${root}/native.c")
set(missing_uri "file://${root}/src/missing.c")

set(open_c_text [=[
#include <stdlib.h>

#warning "open marker"

int open_leak(int value) {
    int* pointer = malloc(sizeof(int));
    *pointer = value;
    return *pointer;
}

int callback(int (*fn)(int), int value) {
    int* pointer = malloc(sizeof(int));
    *pointer = value;
    int result = fn(*pointer);
    free(pointer);
    return result;
}
]=])

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${main_uri}" "${main_text}" open_main)
append_frame("${open_main}")
did_open_payload("${native_c_uri}" "${open_c_text}" open_c)
append_frame("${open_c}")
diagnostic_payload(20 "${native_c_uri}" native_c_pull)
diagnostic_payload(21 "${missing_uri}" missing_pull)
code_action_payload(22 "${native_c_uri}" 0 0 40 0 native_c_actions)
foreach(payload IN ITEMS
    "${native_c_pull}"
    "${missing_pull}"
    "${native_c_actions}"
    "${shutdown}"
    "${exit_message}"
)
    append_frame("${payload}")
endforeach()
run_lsp("${input}" output)

expect_contains("${output}" "\"function\":\"leaky\"")
expect_contains("${output}" "\"source\":\"mosaic-c\"")
expect_contains("${output}" "\"code\":\"CA100\"")
expect_contains("${output}" "\"evidence\":\"proved\"")
expect_contains("${output}" "\"function\":\"open_leak\"")
expect_contains("${output}" "\"code\":\"CA000\"")
expect_contains("${output}" "open marker")

id_chunk("${output}" 20 21 native_pull_chunk)
expect_contains("${native_pull_chunk}" "open_leak")
expect_contains("${native_pull_chunk}" "CA000")
count_occurrences("${native_pull_chunk}" "\"code\":\"CA100\"" open_leak_count)
if(NOT open_leak_count EQUAL 1)
    message(FATAL_ERROR "expected one Tier A CA100 for open_leak, got ${open_leak_count}:\n${native_pull_chunk}")
endif()
expect_absent("${native_pull_chunk}" "\"function\":\"callback\"")

expect_contains("${output}" "\"id\":21,\"result\":{\"kind\":\"full\",\"items\":[]}")
expect_contains("${output}" "\"id\":22,\"result\":[]")
