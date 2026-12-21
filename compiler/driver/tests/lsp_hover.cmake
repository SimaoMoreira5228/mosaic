cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/lsp_support.cmake")

set(root "${WORK_DIR}/hover_project")
file(MAKE_DIRECTORY "${root}/src")
file(WRITE "${root}/mosaic.toml" [=[
[package]
name = "hover"
sources = ["src"]
]=])
set(source "${root}/src/main.mos")
file(WRITE "${source}" [=[module main;

import c "stdlib.h" as libc;

struct Guard {
    id: i32;
    pub fn drop(&mut self) { print(self.id); }
}

fn consume(g: Guard) {}

/// Returns one more.
fn helper(x: i32) -> i32 {
    return x + 1;
}

fn use_helper() -> i32 {
    return helper(1);
}

fn moved_case(cond: bool) {
    var a = Guard { id: 1 };
    consume(move(a));
    let b = a;
    var c = Guard { id: 2 };
    if cond {
        consume(move(c));
    }
    let d = c;
}

fn imported() -> raw<i32> {
    return unsafe { libc.malloc(4 as c_ulong) } as raw<i32>;
}
]=])
file(READ "${source}" source_text)
set(main_uri "file://${source}")
set(missing_uri "file://${root}/src/missing.mos")

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${main_uri}" "${source_text}" open_main)
append_frame("${open_main}")
hover_payload(10 "${main_uri}" 23 12 hover_moved)
hover_payload(11 "${main_uri}" 28 12 hover_maybe_moved)
hover_payload(12 "${main_uri}" 17 12 hover_doc)
hover_payload(13 "${main_uri}" 32 28 hover_c_import)
hover_payload(14 "${missing_uri}" 0 0 hover_missing)
foreach(payload IN ITEMS
    "${hover_moved}"
    "${hover_maybe_moved}"
    "${hover_doc}"
    "${hover_c_import}"
    "${hover_missing}"
    "${shutdown}"
    "${exit_message}"
)
    append_frame("${payload}")
endforeach()
run_lsp("${input}" output)

expect_contains("${output}" "\"hoverProvider\":true")

id_chunk("${output}" 10 11 hover_moved_chunk)
expect_contains("${hover_moved_chunk}" "var a: Guard")
expect_contains("${hover_moved_chunk}" "// ownership: moved")

id_chunk("${output}" 11 12 hover_maybe_chunk)
expect_contains("${hover_maybe_chunk}" "var c: Guard")
expect_contains("${hover_maybe_chunk}" "// ownership: maybe-moved")

id_chunk("${output}" 12 13 hover_doc_chunk)
expect_contains("${hover_doc_chunk}" "fn helper(x: i32) -> i32")
expect_contains("${hover_doc_chunk}" "Returns one more.")

id_chunk("${output}" 13 14 hover_c_chunk)
expect_contains("${hover_c_chunk}" "fn malloc(")
expect_contains("${hover_c_chunk}" "// trust: raw C")
expect_contains("${hover_c_chunk}" "// safety: requires `unsafe`")

expect_contains("${output}" "\"id\":14,\"result\":null")
