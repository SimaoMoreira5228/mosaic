cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/lsp_support.cmake")

set(root "${WORK_DIR}/inlay_project")
file(MAKE_DIRECTORY "${root}/src")
file(WRITE "${root}/mosaic.toml" [=[
[package]
name = "inlay"
sources = ["src"]
]=])
set(source "${root}/src/main.mos")
file(WRITE "${source}" [=[module main;

enum Io { Bad }
enum App { Other }

extend App : From<Io> {
    static fn from(e: Io) -> App { return App.Other; }
}

struct Guard {
    id: i32;
    pub fn drop(&mut self) { print(self.id); }
}

fn open(ok: bool) -> Result<i32, Io> {
    if ok { return Ok(1); }
    return Err(Io.Bad);
}

fn work(ok: bool) -> Result<i32, App> {
    defer print("outer");
    errdefer print("undo");
    var g = Guard { id: 1 };
    let v = try open(ok);
    let moved = move(g);
    return Ok(v + 1);
}
]=])
file(READ "${source}" source_text)
set(main_uri "file://${source}")

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${main_uri}" "${source_text}" open_main)
append_frame("${open_main}")
inlay_hint_payload(10 "${main_uri}" 0 0 40 0 default_hints)
set(enable_cleanup
    [=[{"jsonrpc":"2.0","method":"workspace/didChangeConfiguration","params":{"settings":{"mosaic":{"inlayHints":{"cleanup":true}}}}}]=]
)
inlay_hint_payload(11 "${main_uri}" 0 0 40 0 cleanup_hints)
set(enable_extras
    [=[{"jsonrpc":"2.0","method":"workspace/didChangeConfiguration","params":{"settings":{"inlayHints":{"defers":true,"tryConversions":true}}}}]=]
)
inlay_hint_payload(12 "${main_uri}" 0 0 40 0 full_hints)
foreach(payload IN ITEMS
    "${default_hints}"
    "${enable_cleanup}"
    "${cleanup_hints}"
    "${enable_extras}"
    "${full_hints}"
    "${shutdown}"
    "${exit_message}"
)
    append_frame("${payload}")
endforeach()
run_lsp("${input}" output)

id_chunk("${output}" 10 11 default_chunk)
expect_contains("${default_chunk}" "\"label\":\": Guard\"")
expect_absent("${default_chunk}" "cleanup:")
expect_absent("${default_chunk}" "runs defer")
expect_absent("${default_chunk}" "From<")

id_chunk("${output}" 11 12 cleanup_chunk)
expect_contains("${cleanup_chunk}" "\"label\":\"cleanup: drop g\"")
expect_absent("${cleanup_chunk}" "runs defer")
expect_absent("${cleanup_chunk}" "From<")

id_chunk("${output}" 12 2 full_chunk)
expect_contains("${full_chunk}" "\"label\":\"cleanup: drop g\"")
expect_contains("${full_chunk}" "\"label\":\"cleanup: drop moved\"")
expect_contains("${full_chunk}" "\"label\":\"runs errdefer print(\\\"undo\\\");\"")
expect_contains("${full_chunk}" "\"label\":\"runs defer print(\\\"outer\\\");\"")
expect_contains("${full_chunk}" "\"label\":\"try: From<Io> -> App\"")
string(FIND "${full_chunk}" "runs errdefer print" errdefer_position)
string(FIND "${full_chunk}" "runs defer print" defer_position)
if(defer_position EQUAL -1 OR errdefer_position EQUAL -1 OR defer_position LESS errdefer_position)
    message(FATAL_ERROR "pending defers are not listed in LIFO order:\n${full_chunk}")
endif()
