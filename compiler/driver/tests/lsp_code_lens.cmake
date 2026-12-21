cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/lsp_support.cmake")

set(lenses_root "${WORK_DIR}/lenses_project")
file(MAKE_DIRECTORY "${lenses_root}/src")
file(WRITE "${lenses_root}/mosaic.toml" [=[
[package]
name = "lenses"
sources = ["src"]
]=])
file(WRITE "${lenses_root}/src/main.mos" "module lenses;\n\n@checkfree\nfn constant(xs: i32[3]) -> i32 {\n    return xs[1];\n}\n\n@checkfree\nfn violated(xs: slice<i32>) -> i32 {\n    return xs[0];\n}\n\nfn dynamic(xs: slice<i32>, index: usize) -> i32 {\n    return xs[index];\n}\n\nfn declared(value: i32) -> i32;\n\ntest \"internals\" {\n    let xs = [1, 2, 3];\n    let index = 0;\n    print(xs[index]);\n}\n")
file(READ "${lenses_root}/src/main.mos" lenses_main_text)
set(lenses_main_uri "file://${lenses_root}/src/main.mos")
set(lenses_missing_uri "file://${lenses_root}/src/missing.mos")
set(lenses_shutdown [=[{"jsonrpc":"2.0","id":93,"method":"shutdown"}]=])

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${lenses_main_uri}" "${lenses_main_text}" lenses_open)
append_frame("${lenses_open}")
code_lens_payload(90 "${lenses_main_uri}" lenses_all)
code_lens_payload(91 "${lenses_missing_uri}" lenses_unknown)
set(malformed_lenses
    "{\"jsonrpc\":\"2.0\",\"id\":92,\"method\":\"textDocument/codeLens\",\"params\":{}}"
)
append_frame("${lenses_all}")
append_frame("${lenses_unknown}")
append_frame("${malformed_lenses}")
append_frame("${lenses_shutdown}")
append_frame("${exit_message}")
run_lsp("${input}" lenses_output)

expect_contains("${lenses_output}" "\"codeLensProvider\":{\"resolveProvider\":false}")

id_chunk("${lenses_output}" 90 91 lenses_chunk)
expect_contains("${lenses_chunk}" "{\"range\":{\"start\":{\"line\":3,\"character\":3},\"end\":{\"line\":3,\"character\":11}},\"command\":{\"title\":\"no bounds checks\",\"command\":\"\"}}")
expect_contains("${lenses_chunk}" "{\"range\":{\"start\":{\"line\":8,\"character\":3},\"end\":{\"line\":8,\"character\":11}},\"command\":{\"title\":\"checkfree violated: 1 bounds checks\",\"command\":\"\"}}")
expect_contains("${lenses_chunk}" "{\"range\":{\"start\":{\"line\":12,\"character\":3},\"end\":{\"line\":12,\"character\":10}},\"command\":{\"title\":\"1 bounds checks\",\"command\":\"\"}}")
count_occurrences("${lenses_chunk}" "\"command\":{\"title\":" lenses_count)
if(NOT lenses_count EQUAL 3)
    message(FATAL_ERROR "expected 3 code lenses, got ${lenses_count}:\n${lenses_chunk}")
endif()

expect_contains("${lenses_output}" "\"id\":91,\"result\":[]")
expect_contains("${lenses_output}" "\"id\":92,\"result\":[]")


