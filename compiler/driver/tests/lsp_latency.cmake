cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/lsp_support.cmake")

set(root "${WORK_DIR}/latency_project")
file(MAKE_DIRECTORY "${root}/src")
file(WRITE "${root}/mosaic.toml" [=[
[package]
name = "latency"
sources = ["src"]
]=])

set(source_text "module latency;\n\n")
math(EXPR function_last 499)
foreach(index RANGE 0 ${function_last})
    math(EXPR multiple "${index} % 50")
    if(multiple EQUAL 0)
        string(APPEND source_text "pub fn bulk_${index}(value: i32) -> i32 { return value + ${index}; }\n")
        continue()
    endif()
    string(APPEND source_text
        "fn helper_${index}(value: i32) -> i32 { return value + ${index}; }\n"
    )
endforeach()
string(APPEND source_text "\npub fn hot(value: i32) -> i32 {\n    return hot_ok(value);\n}\n")
string(APPEND source_text "fn hot_ok(value: i32) -> i32 {\n    return value + 1;\n}\n")

set(source "${root}/src/main.mos")
file(WRITE "${source}" "${source_text}")
set(main_uri "file://${source}")

string(REPLACE "return hot_ok(value);" "return true;" edited_text "${source_text}")

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${main_uri}" "${source_text}" open_main)
append_frame("${open_main}")
did_change_payload("${main_uri}" 2 "${edited_text}" edit_main)
append_frame("${edit_main}")
append_frame("${shutdown}")
append_frame("${exit_message}")
file(WRITE "${WORK_DIR}/input.jsonrpc" "${input}")

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E time "${MOSAIC}" lsp
    INPUT_FILE "${WORK_DIR}/input.jsonrpc"
    OUTPUT_VARIABLE timed_output
    ERROR_VARIABLE timed_error
    RESULT_VARIABLE timed_result
    TIMEOUT 60
)
if(NOT timed_result EQUAL 0)
    message(FATAL_ERROR "mosaic lsp exited with ${timed_result}\nstderr:\n${timed_error}")
endif()

expect_contains("${timed_output}" "\"code\":\"E-TYPE-MISMATCH\"")
expect_contains("${timed_output}" "\"message\":\"mismatched types: expected `i32`, found `bool`\"")

string(REGEX MATCH "Elapsed time \\(seconds\\): ([0-9]+(\\.[0-9]+)?)" elapsed_match "${timed_output}")
if(elapsed_match STREQUAL "")
    message(FATAL_ERROR "missing elapsed time from benchmark run:\n${timed_output}")
endif()
set(elapsed "${CMAKE_MATCH_1}")
message(STATUS "lsp single-function-edit diagnostics elapsed ${elapsed}s")
if(elapsed GREATER 30)
    message(FATAL_ERROR "single-function-edit diagnostics took ${elapsed}s, over the 30s CI bound")
endif()
