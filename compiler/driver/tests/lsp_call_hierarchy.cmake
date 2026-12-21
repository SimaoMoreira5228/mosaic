cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/lsp_support.cmake")

set(root "${WORK_DIR}/call_hierarchy_project")
file(MAKE_DIRECTORY "${root}/src")
file(WRITE "${root}/mosaic.toml" [=[
[package]
name = "call_hierarchy"
sources = ["src"]
]=])
set(source "${root}/src/main.mos")
file(WRITE "${source}" [=[module main;

fn leaf(x: i32) -> i32 { return x + 1; }
fn mid(x: i32) -> i32 { return leaf(x) + leaf(x + 1); }
fn top() -> i32 { return mid(2); }
]=])
file(READ "${source}" source_text)
set(main_uri "file://${source}")
set(missing_uri "file://${root}/src/missing.mos")
set(leaf_item "{\"name\":\"leaf\",\"kind\":12,\"uri\":\"${main_uri}\",\"range\":{\"start\":{\"line\":2,\"character\":0},\"end\":{\"line\":2,\"character\":40}},\"selectionRange\":{\"start\":{\"line\":2,\"character\":3},\"end\":{\"line\":2,\"character\":7}}}")
set(mid_item "{\"name\":\"mid\",\"kind\":12,\"uri\":\"${main_uri}\",\"range\":{\"start\":{\"line\":3,\"character\":0},\"end\":{\"line\":3,\"character\":55}},\"selectionRange\":{\"start\":{\"line\":3,\"character\":3},\"end\":{\"line\":3,\"character\":6}}}")

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${main_uri}" "${source_text}" open_main)
append_frame("${open_main}")
call_hierarchy_prepare_payload(10 "${main_uri}" 3 31 prepare_leaf_call)
call_hierarchy_prepare_payload(11 "${main_uri}" 3 3 prepare_mid_decl)
call_hierarchy_prepare_payload(12 "${missing_uri}" 0 0 prepare_missing)
call_hierarchy_prepare_payload(13 "${main_uri}" 1 0 prepare_whitespace)
call_hierarchy_incoming_payload(14 "${leaf_item}" incoming_leaf)
call_hierarchy_outgoing_payload(15 "${mid_item}" outgoing_mid)
call_hierarchy_incoming_payload(16 "${mid_item}" incoming_mid)
set(malformed_incoming
    "{\"jsonrpc\":\"2.0\",\"id\":17,\"method\":\"callHierarchy/incomingCalls\",\"params\":{}}"
)
set(malformed_outgoing
    "{\"jsonrpc\":\"2.0\",\"id\":18,\"method\":\"callHierarchy/outgoingCalls\",\"params\":{}}"
)
foreach(payload IN ITEMS
    "${prepare_leaf_call}"
    "${prepare_mid_decl}"
    "${prepare_missing}"
    "${prepare_whitespace}"
    "${incoming_leaf}"
    "${outgoing_mid}"
    "${incoming_mid}"
    "${malformed_incoming}"
    "${malformed_outgoing}"
    "${shutdown}"
    "${exit_message}"
)
    append_frame("${payload}")
endforeach()
run_lsp("${input}" output)

expect_contains("${output}" "\"callHierarchyProvider\":true")

id_chunk("${output}" 10 11 prepare_leaf_chunk)
expect_contains("${prepare_leaf_chunk}" "\"name\":\"leaf\",\"kind\":12,\"detail\":\"fn leaf(x: i32) -> i32\"")
expect_contains("${prepare_leaf_chunk}" "\"uri\":\"${main_uri}\"")
id_chunk("${output}" 11 12 prepare_mid_chunk)
expect_contains("${prepare_mid_chunk}" "\"name\":\"mid\",\"kind\":12,\"detail\":\"fn mid(x: i32) -> i32\"")
expect_contains("${output}" "\"id\":12,\"result\":[]")
expect_contains("${output}" "\"id\":13,\"result\":[]")

id_chunk("${output}" 14 15 incoming_leaf_chunk)
expect_contains("${incoming_leaf_chunk}" "\"from\":{\"name\":\"mid\"")
expect_contains("${incoming_leaf_chunk}" "{\"start\":{\"line\":3,\"character\":31},\"end\":{\"line\":3,\"character\":38}}")
expect_contains("${incoming_leaf_chunk}" "{\"start\":{\"line\":3,\"character\":41},\"end\":{\"line\":3,\"character\":52}}")
count_occurrences("${incoming_leaf_chunk}" "\"fromRanges\":" incoming_leaf_calls)
if(NOT incoming_leaf_calls EQUAL 1)
    message(FATAL_ERROR "expected one incoming caller for leaf, got ${incoming_leaf_calls}:\n${incoming_leaf_chunk}")
endif()

id_chunk("${output}" 15 16 outgoing_mid_chunk)
expect_contains("${outgoing_mid_chunk}" "\"to\":{\"name\":\"leaf\"")
expect_contains("${outgoing_mid_chunk}" "{\"start\":{\"line\":3,\"character\":31},\"end\":{\"line\":3,\"character\":38}}")
expect_contains("${outgoing_mid_chunk}" "{\"start\":{\"line\":3,\"character\":41},\"end\":{\"line\":3,\"character\":52}}")

id_chunk("${output}" 16 17 incoming_mid_chunk)
expect_contains("${incoming_mid_chunk}" "\"from\":{\"name\":\"top\"")
expect_contains("${incoming_mid_chunk}" "\"start\":{\"line\":4,\"character\":25},\"end\":{\"line\":4,\"character\":31}")

expect_contains("${output}" "\"id\":17,\"result\":[]")
expect_contains("${output}" "\"id\":18,\"result\":[]")
