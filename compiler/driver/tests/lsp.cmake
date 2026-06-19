if(NOT MOSAIC)
    message(FATAL_ERROR "MOSAIC is required")
endif()
if(NOT WORK_DIR)
    message(FATAL_ERROR "WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${WORK_DIR}")

function(escape_json value out)
    string(REPLACE "\\" "\\\\" escaped "${value}")
    string(REPLACE "\"" "\\\"" escaped "${escaped}")
    string(REPLACE "\n" "\\n" escaped "${escaped}")
    string(REPLACE "\r" "\\r" escaped "${escaped}")
    string(REPLACE "\t" "\\t" escaped "${escaped}")
    set(${out} "${escaped}" PARENT_SCOPE)
endfunction()

function(append_frame payload)
    string(LENGTH "${payload}" payload_length)
    set(input "${input}Content-Length: ${payload_length}\r\n\r\n${payload}" PARENT_SCOPE)
endfunction()

function(did_open_payload uri source out)
    escape_json("${source}" escaped)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\",\"languageId\":\"mosaic\",\"version\":1,\"text\":\"${escaped}\"}}}"
        PARENT_SCOPE
    )
endfunction()

function(did_change_payload uri version source out)
    escape_json("${source}" escaped)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didChange\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\",\"version\":${version}},\"contentChanges\":[{\"text\":\"${escaped}\"}]}}"
        PARENT_SCOPE
    )
endfunction()

function(hover_payload id uri line character out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/hover\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"position\":{\"line\":${line},\"character\":${character}}}}"
        PARENT_SCOPE
    )
endfunction()

function(definition_payload id uri line character out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/definition\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"position\":{\"line\":${line},\"character\":${character}}}}"
        PARENT_SCOPE
    )
endfunction()

function(semantic_tokens_payload id uri out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/semanticTokens/full\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"}}}"
        PARENT_SCOPE
    )
endfunction()

function(inlay_hint_payload id uri start_line start_character end_line end_character out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/inlayHint\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"range\":{\"start\":{\"line\":${start_line},\"character\":${start_character}},\"end\":{\"line\":${end_line},\"character\":${end_character}}}}}"
        PARENT_SCOPE
    )
endfunction()

function(completion_payload id uri line character out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/completion\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"position\":{\"line\":${line},\"character\":${character}}}}"
        PARENT_SCOPE
    )
endfunction()

function(references_payload id uri line character include_declaration out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/references\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"position\":{\"line\":${line},\"character\":${character}},\"context\":{\"includeDeclaration\":${include_declaration}}}}"
        PARENT_SCOPE
    )
endfunction()

function(rename_payload id uri line character new_name out)
    escape_json("${new_name}" escaped_name)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/rename\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"position\":{\"line\":${line},\"character\":${character}},\"newName\":\"${escaped_name}\"}}"
        PARENT_SCOPE
    )
endfunction()

function(code_action_payload id uri start_line start_character end_line end_character out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/codeAction\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"range\":{\"start\":{\"line\":${start_line},\"character\":${start_character}},\"end\":{\"line\":${end_line},\"character\":${end_character}}},\"context\":{\"diagnostics\":[]}}}"
        PARENT_SCOPE
    )
endfunction()

function(document_symbol_payload id uri out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/documentSymbol\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"}}}"
        PARENT_SCOPE
    )
endfunction()

function(workspace_symbol_payload id query out)
    escape_json("${query}" escaped_query)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"workspace/symbol\",\"params\":{\"query\":\"${escaped_query}\"}}"
        PARENT_SCOPE
    )
endfunction()

function(signature_help_payload id uri line character out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/signatureHelp\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"position\":{\"line\":${line},\"character\":${character}}}}"
        PARENT_SCOPE
    )
endfunction()

function(folding_range_payload id uri out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/foldingRange\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"}}}"
        PARENT_SCOPE
    )
endfunction()

function(count_occurrences haystack needle out)
    set(count 0)
    set(rest "${haystack}")
    while(TRUE)
        string(FIND "${rest}" "${needle}" found)
        if(found EQUAL -1)
            break()
        endif()
        math(EXPR count "${count} + 1")
        string(LENGTH "${needle}" needle_length)
        math(EXPR next "${found} + ${needle_length}")
        string(SUBSTRING "${rest}" ${next} -1 rest)
    endwhile()
    set(${out} ${count} PARENT_SCOPE)
endfunction()

function(run_lsp input_text out)
    file(WRITE "${WORK_DIR}/input.jsonrpc" "${input_text}")
    execute_process(
        COMMAND "${MOSAIC}" lsp
        INPUT_FILE "${WORK_DIR}/input.jsonrpc"
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error_output
        RESULT_VARIABLE result
        TIMEOUT 60
    )

    if(NOT result EQUAL 0)
        message(FATAL_ERROR "mosaic lsp exited with ${result}\nstderr:\n${error_output}")
    endif()

    set(${out} "${output}" PARENT_SCOPE)
endfunction()

function(expect_contains haystack needle)
    string(FIND "${haystack}" "${needle}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "missing ${needle} in mosaic lsp output:\n${haystack}")
    endif()
endfunction()

function(expect_absent haystack needle)
    string(FIND "${haystack}" "${needle}" found)
    if(NOT found EQUAL -1)
        message(FATAL_ERROR "unexpected ${needle} in mosaic lsp output:\n${haystack}")
    endif()
endfunction()

function(completion_chunk output id out)
    string(FIND "${output}" "\"id\":${id},\"result\":{\"isIncomplete\":false,\"items\":[" start)
    if(start EQUAL -1)
        message(FATAL_ERROR "missing completion response ${id}:\n${output}")
    endif()
    string(SUBSTRING "${output}" ${start} 4000 chunk)
    set(${out} "${chunk}" PARENT_SCOPE)
endfunction()

set(malformed [=[{"jsonrpc":]=])
set(unknown [=[{"jsonrpc":"2.0","id":9,"method":"mosaic/nope"}]=])
set(initialize [=[{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"processId":null,"rootUri":null,"capabilities":{}}}]=])
set(initialized [=[{"jsonrpc":"2.0","method":"initialized","params":{}}]=])
set(shutdown [=[{"jsonrpc":"2.0","id":2,"method":"shutdown"}]=])
set(exit_message [=[{"jsonrpc":"2.0","method":"exit"}]=])

set(source_path "${WORK_DIR}/bad.mos")
file(WRITE "${source_path}" "fn f() -> i32 {\n    return true;\n}\n")
file(READ "${source_path}" source_text)
did_open_payload("file://${source_path}" "${source_text}" source_open)

set(input "")
append_frame("${malformed}")
append_frame("${unknown}")
append_frame("${initialize}")
append_frame("${initialized}")
append_frame("${source_open}")
append_frame("${shutdown}")
append_frame("${exit_message}")
run_lsp("${input}" output)

foreach(needle IN ITEMS
    "\"code\":-32700"
    "\"code\":-32601"
    "\"id\":1"
    "\"textDocumentSync\""
    "\"hoverProvider\":true"
    "\"definitionProvider\":true"
    "\"completionProvider\""
    "\"triggerCharacters\":[\".\",\":\"]"
    "\"method\":\"textDocument/publishDiagnostics\""
    "\"code\":\"E-TYPE-MISMATCH\""
    "\"source\":\"mosaic\""
    "\"line\":1"
    "\"character\":11"
)
    expect_contains("${output}" "${needle}")
endforeach()

set(clean_root "${WORK_DIR}/clean_project")
file(MAKE_DIRECTORY "${clean_root}/src")
file(WRITE "${clean_root}/mosaic.toml" [=[
[package]
name = "clean"
sources = ["src"]
]=])
file(WRITE "${clean_root}/src/util.mos" [=[
module util;

pub fn answer() -> i32 {
    return 42;
}
]=])
file(WRITE "${clean_root}/src/main.mos" [=[
module main;

import util;

fn main() -> i32 {
    return util.answer();
}
]=])
file(READ "${clean_root}/src/main.mos" clean_main_text)
set(clean_main_uri "file://${clean_root}/src/main.mos")

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${clean_main_uri}" "${clean_main_text}" clean_open)
append_frame("${clean_open}")
append_frame("${shutdown}")
append_frame("${exit_message}")
run_lsp("${input}" clean_output)

expect_absent("${clean_output}" "E-RESOLVE-UNKNOWN-MODULE")
expect_absent("${clean_output}" "\"code\":\"E-")
expect_absent("${clean_output}" "src/util.mos")
expect_contains("${clean_output}" "\"uri\":\"${clean_main_uri}\",\"diagnostics\":[]")

set(error_root "${WORK_DIR}/error_project")
file(MAKE_DIRECTORY "${error_root}/src")
file(WRITE "${error_root}/mosaic.toml" [=[
[package]
name = "errors"
sources = ["src"]
]=])
file(WRITE "${error_root}/src/util.mos" [=[
module util;

pub fn answer() -> i32 {
    return true;
}
]=])
file(WRITE "${error_root}/src/main.mos" [=[
module main;

import util;

fn main() -> i32 {
    return util.answer();
}
]=])
file(READ "${error_root}/src/main.mos" error_main_text)
file(READ "${error_root}/src/util.mos" error_util_text)
set(error_main_uri "file://${error_root}/src/main.mos")
set(error_util_uri "file://${error_root}/src/util.mos")

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${error_main_uri}" "${error_main_text}" error_main_open)
append_frame("${error_main_open}")
append_frame("${shutdown}")
append_frame("${exit_message}")
run_lsp("${input}" error_main_output)

expect_absent("${error_main_output}" "E-RESOLVE-UNKNOWN-MODULE")
expect_absent("${error_main_output}" "src/util.mos")
expect_contains("${error_main_output}" "\"uri\":\"${error_main_uri}\",\"diagnostics\":[]")

set(good_util_text [=[
module util;

pub fn answer() -> i32 {
    return 42;
}
]=])

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${error_main_uri}" "${error_main_text}" error_main_open)
append_frame("${error_main_open}")
did_open_payload("${error_util_uri}" "${error_util_text}" error_util_open)
append_frame("${error_util_open}")
did_change_payload("${error_util_uri}" 2 "${good_util_text}" error_util_change)
append_frame("${error_util_change}")
append_frame("{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didSave\",\"params\":{\"textDocument\":{\"uri\":\"${error_util_uri}\"}}}")
append_frame("${shutdown}")
append_frame("${exit_message}")
run_lsp("${input}" error_util_output)

expect_absent("${error_util_output}" "E-RESOLVE-UNKNOWN-MODULE")
expect_contains("${error_util_output}" "\"code\":\"E-TYPE-MISMATCH\"")
string(FIND "${error_util_output}" "\"uri\":\"${error_util_uri}\"" util_publish)
if(util_publish EQUAL -1)
    message(FATAL_ERROR "no diagnostics were published for the imported file:\n${error_util_output}")
endif()
string(SUBSTRING "${error_util_output}" ${util_publish} 700 util_chunk)
expect_contains("${util_chunk}" "\"code\":\"E-TYPE-MISMATCH\"")

string(FIND "${error_util_output}" "\"code\":\"E-TYPE-MISMATCH\"" error_index)
string(FIND "${error_util_output}" "\"uri\":\"${error_util_uri}\",\"diagnostics\":[]" cleared_index)
if(cleared_index EQUAL -1)
    message(FATAL_ERROR "editing the imported file did not clear its diagnostics:\n${error_util_output}")
endif()
if(cleared_index LESS error_index)
    message(FATAL_ERROR "the imported file was cleared before the error was published:\n${error_util_output}")
endif()

set(features_root "${WORK_DIR}/features_project")
file(MAKE_DIRECTORY "${features_root}/src")
file(WRITE "${features_root}/mosaic.toml" [=[
[package]
name = "features"
sources = ["src"]
]=])
file(WRITE "${features_root}/src/util.mos" "module util;\n\npub fn answer() -> i32 {\n    return 42;\n}\n")
file(WRITE "${features_root}/src/main.mos" "module main;\n\nimport util;\n\nstruct Point {\n    x: i32;\n    y: i32;\n}\n\nfn make(value: i32) -> Point {\n    let tmp: i32 = value;\n    return Point { x: tmp, y: value };\n}\n\nfn main() -> i32 {\n    let local: i32 = 7;\n    let p = make(local);\n    return p.x + util.answer();\n}\n")
file(READ "${features_root}/src/main.mos" features_main_text)
set(features_main_uri "file://${features_root}/src/main.mos")
set(features_util_uri "file://${features_root}/src/util.mos")

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${features_main_uri}" "${features_main_text}" features_open)
append_frame("${features_open}")
hover_payload(10 "${features_main_uri}" 16 17 features_hover_local)
hover_payload(11 "${features_main_uri}" 16 13 features_hover_call)
definition_payload(12 "${features_main_uri}" 16 17 features_definition_local)
definition_payload(13 "${features_main_uri}" 17 23 features_definition_cross_module)
hover_payload(14 "${features_main_uri}" 13 0 features_hover_whitespace)
definition_payload(15 "${features_main_uri}" 13 0 features_definition_whitespace)
foreach(payload IN ITEMS
    "${features_hover_local}"
    "${features_hover_call}"
    "${features_definition_local}"
    "${features_definition_cross_module}"
    "${features_hover_whitespace}"
    "${features_definition_whitespace}"
    "${shutdown}"
    "${exit_message}"
)
    append_frame("${payload}")
endforeach()
run_lsp("${input}" features_output)

expect_contains("${features_output}" "\"id\":10,\"result\":{\"contents\":{\"kind\":\"markdown\"")
expect_contains("${features_output}" "let local: i32")
expect_contains("${features_output}" "fn make(value: i32) -> Point")
expect_contains("${features_output}" "\"id\":12,\"result\":{\"uri\":\"${features_main_uri}\",\"range\":{\"start\":{\"line\":15,\"character\":8}")
expect_contains("${features_output}" "\"id\":13,\"result\":{\"uri\":\"${features_util_uri}\"")
expect_contains("${features_output}" "\"id\":14,\"result\":null")
expect_contains("${features_output}" "\"id\":15,\"result\":null")

set(completion_root "${WORK_DIR}/completion_project")
file(MAKE_DIRECTORY "${completion_root}/src")
file(WRITE "${completion_root}/mosaic.toml" [=[
[package]
name = "completion"
sources = ["src"]
]=])
file(WRITE "${completion_root}/src/util.mos" "module util;\n\npub fn answer() -> i32 {\n    return 42;\n}\n\nfn hidden() -> i32 {\n    return 1;\n}\n")
file(WRITE "${completion_root}/src/main.mos" "module main;\n\nimport util;\n\nstruct Point {\n    x: i32;\n    y: i32;\n\n    pub fn magnitude(&self) -> i32 {\n        return self.x;\n    }\n}\n\nfn helper(value: i32) -> i32 {\n    return value;\n}\n\nfn main() -> i32 {\n    let local: i32 = 7;\n    let p = Point { x: 1, y: 2 };\n    \n    return p.x + util.answer() + helper(local);\n}\n")
file(READ "${completion_root}/src/main.mos" completion_main_text)
set(completion_main_uri "file://${completion_root}/src/main.mos")

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${completion_main_uri}" "${completion_main_text}" completion_open)
append_frame("${completion_open}")
completion_payload(20 "${completion_main_uri}" 20 0 completion_empty)
completion_payload(21 "${completion_main_uri}" 21 13 completion_member)
completion_payload(22 "${completion_main_uri}" 21 22 completion_module)
completion_payload(23 "${completion_main_uri}" 19 0 completion_whitespace)
foreach(payload IN ITEMS
    "${completion_empty}"
    "${completion_member}"
    "${completion_module}"
    "${completion_whitespace}"
    "${shutdown}"
    "${exit_message}"
)
    append_frame("${payload}")
endforeach()
run_lsp("${input}" completion_output)

completion_chunk("${completion_output}" 20 completion_empty_chunk)
expect_contains("${completion_empty_chunk}" "\"label\":\"local\"")
expect_contains("${completion_empty_chunk}" "\"label\":\"helper\"")

completion_chunk("${completion_output}" 21 completion_member_chunk)
expect_contains("${completion_member_chunk}" "\"label\":\"x\",\"kind\":5")
expect_contains("${completion_member_chunk}" "\"label\":\"y\",\"kind\":5")
expect_contains("${completion_member_chunk}" "\"label\":\"magnitude\",\"kind\":2")

completion_chunk("${completion_output}" 22 completion_module_chunk)
expect_contains("${completion_module_chunk}" "\"label\":\"answer\"")
expect_absent("${completion_module_chunk}" "hidden")

completion_chunk("${completion_output}" 23 completion_whitespace_chunk)
expect_contains("${completion_whitespace_chunk}" "\"label\":\"local\"")

function(id_chunk output id next_id out)
    string(FIND "${output}" "\"id\":${id},\"result\":" start)
    if(start EQUAL -1)
        message(FATAL_ERROR "missing response ${id} in mosaic lsp output:\n${output}")
    endif()
    string(FIND "${output}" "\"id\":${next_id}," stop)
    if(stop EQUAL -1)
        message(FATAL_ERROR "missing response ${next_id} in mosaic lsp output:\n${output}")
    endif()
    math(EXPR length "${stop} - ${start}")
    string(SUBSTRING "${output}" ${start} ${length} chunk)
    set(${out} "${chunk}" PARENT_SCOPE)
endfunction()

set(references_root "${WORK_DIR}/references_project")
file(MAKE_DIRECTORY "${references_root}/src")
file(WRITE "${references_root}/mosaic.toml" [=[
[package]
name = "references"
sources = ["src"]
]=])
file(WRITE "${references_root}/src/util.mos" "module util;\n\npub fn answer() -> i32 {\n    return 42;\n}\n")
file(WRITE "${references_root}/src/main.mos" "module main;\n\nimport util;\n\n@export(\"local_export\")\nfn local_exported() -> i32 {\n    return 1;\n}\n\nfn main() -> i32 {\n    let local: i32 = 7;\n    let copy: i32 = local;\n    return local + copy + util.answer() + local_exported();\n}\n")
file(READ "${references_root}/src/main.mos" references_main_text)
set(references_main_uri "file://${references_root}/src/main.mos")
set(references_util_uri "file://${references_root}/src/util.mos")

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${references_main_uri}" "${references_main_text}" references_open)
append_frame("${references_open}")
references_payload(30 "${references_main_uri}" 12 12 true references_local)
references_payload(31 "${references_main_uri}" 12 32 true references_imported)
references_payload(32 "${references_main_uri}" 8 0 true references_outside)
rename_payload(33 "${references_main_uri}" 12 12 "renamed" rename_local)
rename_payload(34 "${references_main_uri}" 8 0 "renamed" rename_whitespace)
rename_payload(35 "${references_main_uri}" 12 43 "renamed_exported" rename_exported)
foreach(payload IN ITEMS
    "${references_local}"
    "${references_imported}"
    "${references_outside}"
    "${rename_local}"
    "${rename_whitespace}"
    "${rename_exported}"
    "${shutdown}"
    "${exit_message}"
)
    append_frame("${payload}")
endforeach()
run_lsp("${input}" references_output)

expect_contains("${references_output}" "\"referencesProvider\":true")
expect_contains("${references_output}" "\"renameProvider\":true")

id_chunk("${references_output}" 30 31 references_local_chunk)
expect_contains("${references_local_chunk}" "{\"uri\":\"${references_main_uri}\",\"range\":{\"start\":{\"line\":10,\"character\":8},\"end\":{\"line\":10,\"character\":13}}}")
expect_contains("${references_local_chunk}" "{\"uri\":\"${references_main_uri}\",\"range\":{\"start\":{\"line\":11,\"character\":20},\"end\":{\"line\":11,\"character\":25}}}")
expect_contains("${references_local_chunk}" "{\"uri\":\"${references_main_uri}\",\"range\":{\"start\":{\"line\":12,\"character\":11},\"end\":{\"line\":12,\"character\":16}}}")
count_occurrences("${references_local_chunk}" "\"uri\":" references_local_count)
if(NOT references_local_count EQUAL 3)
    message(FATAL_ERROR "expected 3 references for the local, got ${references_local_count}:\n${references_local_chunk}")
endif()

id_chunk("${references_output}" 31 32 references_imported_chunk)
expect_contains("${references_imported_chunk}" "{\"uri\":\"${references_util_uri}\",\"range\":{\"start\":{\"line\":2,\"character\":7},\"end\":{\"line\":2,\"character\":13}}}")
expect_contains("${references_imported_chunk}" "{\"uri\":\"${references_main_uri}\",\"range\":{\"start\":{\"line\":12,\"character\":31},\"end\":{\"line\":12,\"character\":37}}}")
count_occurrences("${references_imported_chunk}" "\"uri\":" references_imported_count)
if(NOT references_imported_count EQUAL 2)
    message(FATAL_ERROR "expected 2 references for the imported function, got ${references_imported_count}:\n${references_imported_chunk}")
endif()

id_chunk("${references_output}" 32 33 references_outside_chunk)
expect_contains("${references_outside_chunk}" "\"result\":[]")

id_chunk("${references_output}" 33 34 rename_local_chunk)
expect_contains("${rename_local_chunk}" "{\"documentChanges\":[{\"textDocument\":{\"uri\":\"${references_main_uri}\"},\"edits\":[")
expect_contains("${rename_local_chunk}" "{\"range\":{\"start\":{\"line\":10,\"character\":8},\"end\":{\"line\":10,\"character\":13}},\"newText\":\"renamed\"}")
expect_contains("${rename_local_chunk}" "{\"range\":{\"start\":{\"line\":11,\"character\":20},\"end\":{\"line\":11,\"character\":25}},\"newText\":\"renamed\"}")
expect_contains("${rename_local_chunk}" "{\"range\":{\"start\":{\"line\":12,\"character\":11},\"end\":{\"line\":12,\"character\":16}},\"newText\":\"renamed\"}")
count_occurrences("${rename_local_chunk}" "\"newText\":\"renamed\"" rename_local_count)
if(NOT rename_local_count EQUAL 3)
    message(FATAL_ERROR "expected 3 edits for the local rename, got ${rename_local_count}:\n${rename_local_chunk}")
endif()

id_chunk("${references_output}" 34 35 rename_whitespace_chunk)
expect_contains("${rename_whitespace_chunk}" "\"result\":null")
expect_contains("${references_output}" "\"id\":35,\"result\":null")

set(fixes_root "${WORK_DIR}/fixes_project")
file(MAKE_DIRECTORY "${fixes_root}/src")
file(WRITE "${fixes_root}/mosaic.toml" [=[
[package]
name = "fixes"
sources = ["src"]
]=])
file(WRITE "${fixes_root}/src/main.mos" [=[
module main;

struct Point {
    x: i32;
}

@export("point_x")
fn point_x(p: Point) -> i32 {
    return p.x;
}
]=])
file(READ "${fixes_root}/src/main.mos" fixes_main_text)
set(fixes_main_uri "file://${fixes_root}/src/main.mos")

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${fixes_main_uri}" "${fixes_main_text}" fixes_open)
append_frame("${fixes_open}")
code_action_payload(40 "${fixes_main_uri}" 6 0 6 18 fixes_action)
code_action_payload(41 "${fixes_main_uri}" 8 4 8 4 fixes_unrelated)
foreach(payload IN ITEMS
    "${fixes_action}"
    "${fixes_unrelated}"
    "${shutdown}"
    "${exit_message}"
)
    append_frame("${payload}")
endforeach()
run_lsp("${input}" fixes_output)

expect_contains("${fixes_output}" "\"codeActionProvider\":true")
id_chunk("${fixes_output}" 40 41 fixes_action_chunk)
expect_contains("${fixes_action_chunk}" "\"kind\":\"quickfix\"")
expect_contains("${fixes_action_chunk}" "\"title\":\"add @repr(C)\"")
expect_contains("${fixes_action_chunk}" "\"documentChanges\":[{\"textDocument\":{\"uri\":\"${fixes_main_uri}\"},\"edits\":[{\"range\":{\"start\":{\"line\":2,\"character\":0},\"end\":{\"line\":2,\"character\":0}},\"newText\":\"@repr(C)\\n\"}]}]")
expect_contains("${fixes_output}" "\"id\":41,\"result\":[]")

function(semantic_data_chunk output id out)
    set(marker "\"id\":${id},\"result\":{\"data\":[")
    string(FIND "${output}" "${marker}" start)
    if(start EQUAL -1)
        message(FATAL_ERROR "missing semantic tokens response ${id}:\n${output}")
    endif()
    string(LENGTH "${marker}" marker_length)
    math(EXPR begin "${start} + ${marker_length}")
    string(SUBSTRING "${output}" ${begin} -1 tail)
    string(FIND "${tail}" "]" stop)
    if(stop EQUAL -1)
        message(FATAL_ERROR "unterminated semantic tokens data ${id}:\n${output}")
    endif()
    string(SUBSTRING "${tail}" 0 ${stop} chunk)
    set(${out} "${chunk}" PARENT_SCOPE)
endfunction()

function(decode_semantic_tokens chunk out)
    string(REGEX MATCHALL "[0-9]+" numbers "${chunk}")
    list(LENGTH numbers total)
    if(total EQUAL 0)
        message(FATAL_ERROR "semantic tokens are empty")
    endif()
    math(EXPR remainder "${total} % 5")
    if(NOT remainder EQUAL 0)
        message(FATAL_ERROR "semantic tokens are not a multiple of five: ${chunk}")
    endif()

    math(EXPR groups "${total} / 5")
    math(EXPR last "${groups} - 1")
    set(line 0)
    set(character 0)
    set(decoded "")
    foreach(i RANGE 0 ${last})
        math(EXPR base "${i} * 5")
        math(EXPR a "${base} + 1")
        math(EXPR b "${base} + 2")
        math(EXPR c "${base} + 3")
        math(EXPR d "${base} + 4")
        list(GET numbers ${base} line_delta)
        list(GET numbers ${a} start_delta)
        list(GET numbers ${b} length)
        list(GET numbers ${c} token_type)
        list(GET numbers ${d} modifiers)

        if(line_delta LESS 0)
            message(FATAL_ERROR "negative line delta in semantic tokens: ${chunk}")
        endif()
        math(EXPR line "${line} + ${line_delta}")
        if(line_delta EQUAL 0)
            if(start_delta LESS 0)
                message(FATAL_ERROR "negative start delta in semantic tokens: ${chunk}")
            endif()
            math(EXPR character "${character} + ${start_delta}")
        else()
            set(character ${start_delta})
        endif()

        list(APPEND decoded "${line}:${character}:${length}:${token_type}:${modifiers}")
    endforeach()
    set(${out} "${decoded}" PARENT_SCOPE)
endfunction()

function(expect_token tokens expected)
    list(FIND ${tokens} "${expected}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "missing token ${expected} in ${${tokens}}: ${${tokens}}")
    endif()
endfunction()

set(tokens_root "${WORK_DIR}/tokens_project")
file(MAKE_DIRECTORY "${tokens_root}/src")
file(WRITE "${tokens_root}/mosaic.toml" [=[
[package]
name = "tokens"
sources = ["src"]
]=])
file(WRITE "${tokens_root}/src/main.mos" "module sample;\n\nstruct Point {\n    x: i32;\n    y: i32;\n}\n\nfn make(value: i32) -> Point {\n    let local = value;\n    return Point { x: local, y: value };\n}\n\n// a comment\nfn main() -> i32 {\n    let p = make(7);\n    let text = \"hello\";\n    return p.x + 1;\n}\n")
file(READ "${tokens_root}/src/main.mos" tokens_main_text)
set(tokens_main_uri "file://${tokens_root}/src/main.mos")

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${tokens_main_uri}" "${tokens_main_text}" tokens_open)
append_frame("${tokens_open}")
semantic_tokens_payload(50 "${tokens_main_uri}" semantic_tokens)
inlay_hint_payload(51 "${tokens_main_uri}" 0 0 30 0 inlay_whole)
inlay_hint_payload(52 "${tokens_main_uri}" 0 0 1 0 inlay_outside)
semantic_tokens_payload(53 "file://${tokens_root}/src/missing.mos" semantic_unknown)
inlay_hint_payload(54 "file://${tokens_root}/src/missing.mos" 0 0 30 0 inlay_unknown)
set(malformed_tokens "{\"jsonrpc\":\"2.0\",\"id\":55,\"method\":\"textDocument/semanticTokens/full\",\"params\":{}}")
set(malformed_hints "{\"jsonrpc\":\"2.0\",\"id\":56,\"method\":\"textDocument/inlayHint\",\"params\":{\"textDocument\":{}}}")
foreach(payload IN ITEMS
    "${semantic_tokens}"
    "${inlay_whole}"
    "${inlay_outside}"
    "${semantic_unknown}"
    "${inlay_unknown}"
    "${malformed_tokens}"
    "${malformed_hints}"
    "${shutdown}"
    "${exit_message}"
)
    append_frame("${payload}")
endforeach()
run_lsp("${input}" tokens_output)

expect_contains("${tokens_output}" "\"semanticTokensProvider\":{\"legend\":{\"tokenTypes\":[\"namespace\",\"type\",\"enum\",\"enumMember\",\"struct\",\"typeParameter\",\"parameter\",\"variable\",\"property\",\"function\",\"method\",\"keyword\",\"string\",\"number\",\"operator\",\"comment\"],\"tokenModifiers\":[]},\"full\":true}")
expect_contains("${tokens_output}" "\"inlayHintProvider\":{\"resolveProvider\":false}")

semantic_data_chunk("${tokens_output}" 50 semantic_chunk)
decode_semantic_tokens("${semantic_chunk}" semantic_decoded)
list(LENGTH semantic_decoded semantic_count)
if(semantic_count LESS 20)
    message(FATAL_ERROR "expected a populated semantic token stream, got ${semantic_count}: ${semantic_decoded}")
endif()
expect_token(semantic_decoded "7:0:2:11:0")
expect_token(semantic_decoded "7:3:4:9:0")
expect_token(semantic_decoded "7:8:5:6:0")
expect_token(semantic_decoded "8:8:5:7:0")
expect_token(semantic_decoded "12:0:12:15:0")
expect_token(semantic_decoded "15:15:7:12:0")

id_chunk("${tokens_output}" 51 52 inlay_whole_chunk)
expect_contains("${inlay_whole_chunk}" "{\"position\":{\"line\":8,\"character\":13},\"label\":\": i32\",\"kind\":1}")
expect_contains("${inlay_whole_chunk}" "{\"position\":{\"line\":14,\"character\":9},\"label\":\": Point\",\"kind\":1}")
expect_contains("${inlay_whole_chunk}" "{\"position\":{\"line\":14,\"character\":17},\"label\":\"value:\",\"kind\":2}")
expect_contains("${tokens_output}" "\"id\":52,\"result\":[]")

id_chunk("${tokens_output}" 53 54 semantic_unknown_chunk)
expect_contains("${semantic_unknown_chunk}" "\"result\":{\"data\":[]}")
expect_contains("${tokens_output}" "\"id\":54,\"result\":[]")
expect_contains("${tokens_output}" "\"id\":55,\"result\":{\"data\":[]}")
expect_contains("${tokens_output}" "\"id\":56,\"result\":[]")

set(symbols_root "${WORK_DIR}/symbols_project")
file(MAKE_DIRECTORY "${symbols_root}/src")
file(WRITE "${symbols_root}/mosaic.toml" [=[
[package]
name = "symbols"
sources = ["src"]
]=])
file(WRITE "${symbols_root}/src/main.mos" [=[module sample;

struct Point {
    x: i32;
    y: i32;
}

enum Color {
    Red,
    Green
}

const LIMIT: i32 = 3;

fn one_line() -> i32 { return 1; }

fn make(value: i32) -> Point {
    let tmp = value;
    return Point { x: tmp, y: value };
}

test "adds" {
    let p = make(7);
    let local = p.x;
}
]=])
file(READ "${symbols_root}/src/main.mos" symbols_main_text)
set(symbols_main_uri "file://${symbols_root}/src/main.mos")
set(symbols_missing_uri "file://${symbols_root}/src/missing.mos")
set(symbols_shutdown [=[{"jsonrpc":"2.0","id":74,"method":"shutdown"}]=])

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${symbols_main_uri}" "${symbols_main_text}" symbols_open)
append_frame("${symbols_open}")
document_symbol_payload(60 "${symbols_main_uri}" symbols_document)
workspace_symbol_payload(61 "make" symbols_workspace_make)
workspace_symbol_payload(62 "" symbols_workspace_empty)
workspace_symbol_payload(63 "zzz" symbols_workspace_missing)
signature_help_payload(64 "${symbols_main_uri}" 22 17 symbols_signature_inside)
signature_help_payload(65 "${symbols_main_uri}" 1 0 symbols_signature_outside)
folding_range_payload(66 "${symbols_main_uri}" symbols_folding)
document_symbol_payload(67 "${symbols_missing_uri}" symbols_document_unknown)
signature_help_payload(68 "${symbols_missing_uri}" 0 0 symbols_signature_unknown)
folding_range_payload(69 "${symbols_missing_uri}" symbols_folding_unknown)
set(malformed_document_symbol
    "{\"jsonrpc\":\"2.0\",\"id\":70,\"method\":\"textDocument/documentSymbol\",\"params\":{}}"
)
set(malformed_workspace_symbol
    "{\"jsonrpc\":\"2.0\",\"id\":71,\"method\":\"workspace/symbol\",\"params\":{}}"
)
set(malformed_signature_help
    "{\"jsonrpc\":\"2.0\",\"id\":72,\"method\":\"textDocument/signatureHelp\",\"params\":{\"textDocument\":{}}}"
)
set(malformed_folding_range
    "{\"jsonrpc\":\"2.0\",\"id\":73,\"method\":\"textDocument/foldingRange\",\"params\":{\"textDocument\":{}}}"
)
foreach(payload IN ITEMS
    "${symbols_document}"
    "${symbols_workspace_make}"
    "${symbols_workspace_empty}"
    "${symbols_workspace_missing}"
    "${symbols_signature_inside}"
    "${symbols_signature_outside}"
    "${symbols_folding}"
    "${symbols_document_unknown}"
    "${symbols_signature_unknown}"
    "${symbols_folding_unknown}"
    "${malformed_document_symbol}"
    "${malformed_workspace_symbol}"
    "${malformed_signature_help}"
    "${malformed_folding_range}"
    "${symbols_shutdown}"
    "${exit_message}"
)
    append_frame("${payload}")
endforeach()
run_lsp("${input}" symbols_output)

expect_contains("${symbols_output}" "\"documentSymbolProvider\":true")
expect_contains("${symbols_output}" "\"workspaceSymbolProvider\":true")
expect_contains("${symbols_output}" "\"foldingRangeProvider\":true")
expect_contains("${symbols_output}" "\"signatureHelpProvider\":{\"triggerCharacters\":[\"(\",\",\"]}")

id_chunk("${symbols_output}" 60 61 symbols_document_chunk)
expect_contains("${symbols_document_chunk}" "\"name\":\"sample\",\"kind\":2")
expect_contains("${symbols_document_chunk}" "\"name\":\"make\",\"kind\":12,\"range\":{\"start\":{\"line\":16,\"character\":0},\"end\":{\"line\":19,\"character\":1}},\"selectionRange\":{\"start\":{\"line\":16,\"character\":3},\"end\":{\"line\":16,\"character\":7}}")
expect_contains("${symbols_document_chunk}" "\"name\":\"Point\",\"kind\":23")
expect_contains("${symbols_document_chunk}" "\"name\":\"x\",\"kind\":8")
expect_contains("${symbols_document_chunk}" "\"name\":\"Red\",\"kind\":22")

id_chunk("${symbols_output}" 61 62 symbols_workspace_chunk)
expect_contains("${symbols_workspace_chunk}" "\"name\":\"make\",\"kind\":12,\"location\":{\"uri\":\"${symbols_main_uri}\",\"range\":{\"start\":{\"line\":16,\"character\":0},\"end\":{\"line\":19,\"character\":1}}}")

id_chunk("${symbols_output}" 62 63 symbols_workspace_empty_chunk)
expect_contains("${symbols_workspace_empty_chunk}" "\"result\":[]")
id_chunk("${symbols_output}" 63 64 symbols_workspace_missing_chunk)
expect_contains("${symbols_workspace_missing_chunk}" "\"result\":[]")

id_chunk("${symbols_output}" 64 65 symbols_signature_chunk)
expect_contains("${symbols_signature_chunk}" "\"label\":\"make(value: i32) -> Point\"")
expect_contains("${symbols_signature_chunk}" "\"label\":\"value: i32\"")
expect_contains("${symbols_signature_chunk}" "\"activeParameter\":0")
id_chunk("${symbols_output}" 65 66 symbols_signature_outside_chunk)
expect_contains("${symbols_signature_outside_chunk}" "\"result\":null")

id_chunk("${symbols_output}" 66 67 symbols_folding_chunk)
expect_contains("${symbols_folding_chunk}" "{\"startLine\":2,\"endLine\":5}")
expect_contains("${symbols_folding_chunk}" "{\"startLine\":7,\"endLine\":10}")
expect_contains("${symbols_folding_chunk}" "{\"startLine\":16,\"endLine\":19}")
expect_contains("${symbols_folding_chunk}" "{\"startLine\":21,\"endLine\":24}")
expect_absent("${symbols_folding_chunk}" "{\"startLine\":14,\"endLine\":14}")

id_chunk("${symbols_output}" 67 68 symbols_document_unknown_chunk)
expect_contains("${symbols_document_unknown_chunk}" "\"result\":[]")
id_chunk("${symbols_output}" 68 69 symbols_signature_unknown_chunk)
expect_contains("${symbols_signature_unknown_chunk}" "\"result\":null")
id_chunk("${symbols_output}" 69 70 symbols_folding_unknown_chunk)
expect_contains("${symbols_folding_unknown_chunk}" "\"result\":[]")

expect_contains("${symbols_output}" "\"id\":70,\"result\":[]")
expect_contains("${symbols_output}" "\"id\":71,\"result\":[]")
expect_contains("${symbols_output}" "\"id\":72,\"result\":null")
expect_contains("${symbols_output}" "\"id\":73,\"result\":[]")
