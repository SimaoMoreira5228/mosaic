cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/lsp_support.cmake")

set(root "${WORK_DIR}/formatting_project")
file(MAKE_DIRECTORY "${root}/src")
file(WRITE "${root}/mosaic.toml" [=[
[package]
name = "formatting"
sources = ["src"]
]=])
set(source "${root}/src/main.mos")
file(WRITE "${source}" "module main;\n\nfn add(a:i32,b:i32)->i32{return a+b;}\n")
file(READ "${source}" source_text)
set(main_uri "file://${source}")
set(missing_uri "file://${root}/src/missing.mos")

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${main_uri}" "${source_text}" open_main)
append_frame("${open_main}")
formatting_payload(10 "${main_uri}" formatting_main)
formatting_payload(11 "${missing_uri}" formatting_missing)
set(malformed_formatting
    "{\"jsonrpc\":\"2.0\",\"id\":12,\"method\":\"textDocument/formatting\",\"params\":{}}"
)
append_frame("${formatting_main}")
append_frame("${formatting_missing}")
append_frame("${malformed_formatting}")
append_frame("${shutdown}")
append_frame("${exit_message}")
run_lsp("${input}" output)

expect_contains("${output}" "\"documentFormattingProvider\":true")

id_chunk("${output}" 10 11 formatting_chunk)
expect_contains("${formatting_chunk}" "\"range\":{\"start\":{\"line\":0,\"character\":0},\"end\":{\"line\":3,\"character\":0}},\"newText\":\"module main;\\n\\nfn add(a: i32, b: i32) -> i32 { return a + b; }\\n\"")
expect_contains("${formatting_chunk}" "\"range\":")
count_occurrences("${formatting_chunk}" "\"newText\":" formatting_edits)
if(NOT formatting_edits EQUAL 1)
    message(FATAL_ERROR "expected one whole-document formatting edit, got ${formatting_edits}:\n${formatting_chunk}")
endif()

expect_contains("${output}" "\"id\":11,\"result\":null")
expect_contains("${output}" "\"id\":12,\"result\":null")
