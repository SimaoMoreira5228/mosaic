cmake_minimum_required(VERSION 3.25)

file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/bad.mos" "fn flag() -> bool {\n    return 1;\n}\n")
file(WRITE "${WORK_DIR}/good.mos" "fn main() {}\n")
file(WRITE "${WORK_DIR}/duplicate.mos" "fn f() {}\nfn f() {}\nfn main() {}\n")

function(json_get json out)
    string(JSON value ERROR_VARIABLE json_error GET "${json}" ${ARGN})
    if(json_error)
        message(FATAL_ERROR "invalid JSON or missing ${ARGN}: ${json_error}\n${json}")
    endif()
    set(${out} "${value}" PARENT_SCOPE)
endfunction()

execute_process(
    COMMAND "${MOSAIC}" check --format=json "${WORK_DIR}/bad.mos"
    OUTPUT_VARIABLE json
    ERROR_VARIABLE json_err
    RESULT_VARIABLE json_code
)
if(json_code EQUAL 0)
    message(FATAL_ERROR "check --format=json accepted a file with a type error")
endif()

string(JSON diagnostic_count ERROR_VARIABLE json_error LENGTH "${json}" diagnostics)
if(json_error)
    message(FATAL_ERROR "stdout is not a JSON diagnostics object: ${json_error}\n${json}")
endif()
if(NOT diagnostic_count EQUAL 1)
    message(FATAL_ERROR "expected 1 diagnostic, got ${diagnostic_count}\n${json}")
endif()

json_get("${json}" code diagnostics 0 code)
json_get("${json}" severity diagnostics 0 severity)
json_get("${json}" file diagnostics 0 file)
json_get("${json}" message diagnostics 0 message)
json_get("${json}" start_line diagnostics 0 start line)
json_get("${json}" start_column diagnostics 0 start column)
json_get("${json}" end_line diagnostics 0 end line)
json_get("${json}" end_column diagnostics 0 end column)
json_get("${json}" byte_start diagnostics 0 byte_start)
json_get("${json}" byte_end diagnostics 0 byte_end)
string(JSON note_count ERROR_VARIABLE json_error LENGTH "${json}" diagnostics 0 notes)
if(json_error)
    message(FATAL_ERROR "invalid notes array: ${json_error}")
endif()
json_get("${json}" error_count errors)
json_get("${json}" warning_count warnings)

if(NOT code STREQUAL "E-TYPE-MISMATCH")
    message(FATAL_ERROR "unexpected code '${code}'")
endif()
if(NOT severity STREQUAL "error")
    message(FATAL_ERROR "unexpected severity '${severity}'")
endif()
if(NOT file MATCHES "bad\\.mos$")
    message(FATAL_ERROR "unexpected file '${file}'")
endif()
if(message STREQUAL "")
    message(FATAL_ERROR "empty diagnostic message")
endif()
if(NOT start_line EQUAL 2 OR NOT start_column EQUAL 12)
    message(FATAL_ERROR "unexpected start ${start_line}:${start_column}")
endif()
if(NOT end_line EQUAL 2 OR NOT end_column EQUAL 13)
    message(FATAL_ERROR "unexpected end ${end_line}:${end_column}")
endif()
if(NOT byte_start EQUAL 31 OR NOT byte_end EQUAL 32)
    message(FATAL_ERROR "unexpected byte range ${byte_start}..${byte_end}")
endif()
if(NOT note_count EQUAL 0)
    message(FATAL_ERROR "unexpected notes on a type error")
endif()
if(NOT error_count EQUAL 1 OR NOT warning_count EQUAL 0)
    message(FATAL_ERROR "unexpected counts errors=${error_count} warnings=${warning_count}")
endif()

execute_process(
    COMMAND "${MOSAIC}" check --format=json "${WORK_DIR}/duplicate.mos"
    OUTPUT_VARIABLE duplicate_json
    RESULT_VARIABLE duplicate_code
)
if(duplicate_code EQUAL 0)
    message(FATAL_ERROR "check --format=json accepted a duplicate definition")
endif()

json_get("${duplicate_json}" duplicate_ok diagnostics 0 code)
string(JSON duplicate_notes ERROR_VARIABLE json_error LENGTH "${duplicate_json}" diagnostics 0 notes)
if(json_error)
    message(FATAL_ERROR "invalid duplicate notes array: ${json_error}")
endif()
json_get("${duplicate_json}" note_code diagnostics 0 notes 0 code)
json_get("${duplicate_json}" note_message diagnostics 0 notes 0 message)
json_get("${duplicate_json}" note_line diagnostics 0 notes 0 start line)
json_get("${duplicate_json}" note_severity diagnostics 0 notes 0 severity)

if(NOT duplicate_ok STREQUAL "E-RESOLVE-DUPLICATE")
    message(FATAL_ERROR "unexpected duplicate code '${duplicate_ok}'")
endif()
if(NOT duplicate_notes EQUAL 1)
    message(FATAL_ERROR "expected one nested note, got ${duplicate_notes}")
endif()
if(NOT note_message STREQUAL "first defined here")
    message(FATAL_ERROR "unexpected note '${note_message}'")
endif()
if(NOT note_line EQUAL 1)
    message(FATAL_ERROR "expected the note on line 1, got ${note_line}")
endif()
if(NOT note_severity STREQUAL "note")
    message(FATAL_ERROR "unexpected note severity '${note_severity}'")
endif()

string(JSON bad_fix_count ERROR_VARIABLE bad_fix_error GET "${json}" diagnostics 0 fixes)
if(NOT bad_fix_error)
    message(FATAL_ERROR "a diagnostic without a fix carries a fixes payload")
endif()

file(WRITE "${WORK_DIR}/fix.mos" [=[
struct Point {
    x: i32;
}

@export("point_x")
fn point_x(p: Point) -> i32 {
    return p.x;
}
]=])

execute_process(
    COMMAND "${MOSAIC}" check --format=json "${WORK_DIR}/fix.mos"
    OUTPUT_VARIABLE fix_json
    RESULT_VARIABLE fix_result
)
if(fix_result EQUAL 0)
    message(FATAL_ERROR "check --format=json accepted an exported plain struct")
endif()

json_get("${fix_json}" fix_code diagnostics 0 code)
string(JSON fix_count ERROR_VARIABLE json_error LENGTH "${fix_json}" diagnostics 0 fixes)
if(json_error)
    message(FATAL_ERROR "invalid fixes array: ${json_error}\n${fix_json}")
endif()
json_get("${fix_json}" fix_description diagnostics 0 fixes 0 description)
string(JSON fix_edit_count ERROR_VARIABLE json_error LENGTH "${fix_json}" diagnostics 0 fixes 0 edits)
if(json_error)
    message(FATAL_ERROR "invalid fix edits array: ${json_error}\n${fix_json}")
endif()
json_get("${fix_json}" fix_file diagnostics 0 fixes 0 edits 0 file)
json_get("${fix_json}" fix_byte_start diagnostics 0 fixes 0 edits 0 byte_start)
json_get("${fix_json}" fix_byte_end diagnostics 0 fixes 0 edits 0 byte_end)
json_get("${fix_json}" fix_line diagnostics 0 fixes 0 edits 0 start line)
json_get("${fix_json}" fix_column diagnostics 0 fixes 0 edits 0 start column)
json_get("${fix_json}" fix_text diagnostics 0 fixes 0 edits 0 text)

if(NOT fix_code STREQUAL "E-TYPE-EXPORT")
    message(FATAL_ERROR "unexpected fix code '${fix_code}'")
endif()
if(NOT fix_count EQUAL 1 OR NOT fix_edit_count EQUAL 1)
    message(FATAL_ERROR "expected one fix with one edit, got ${fix_count}/${fix_edit_count}")
endif()
if(NOT fix_description STREQUAL "add @repr(C)")
    message(FATAL_ERROR "unexpected fix description '${fix_description}'")
endif()
if(NOT fix_file MATCHES "fix\\.mos$")
    message(FATAL_ERROR "unexpected fix file '${fix_file}'")
endif()
if(NOT fix_byte_start EQUAL 0 OR NOT fix_byte_end EQUAL 0)
    message(FATAL_ERROR "unexpected fix byte range ${fix_byte_start}..${fix_byte_end}")
endif()
if(NOT fix_line EQUAL 1 OR NOT fix_column EQUAL 1)
    message(FATAL_ERROR "unexpected fix position ${fix_line}:${fix_column}")
endif()
string(ASCII 10 newline)
string(LENGTH "${fix_text}" fix_text_length)
string(SUBSTRING "${fix_text}" 0 8 fix_text_body)
string(SUBSTRING "${fix_text}" 8 1 fix_text_last)
if(NOT fix_text_length EQUAL 9 OR NOT fix_text_body STREQUAL "@repr(C)" OR
    NOT fix_text_last STREQUAL "${newline}")
    message(FATAL_ERROR "unexpected fix text '${fix_text}'")
endif()

execute_process(
    COMMAND "${MOSAIC}" check --format=json "${WORK_DIR}/good.mos"
    OUTPUT_VARIABLE clean_json
    RESULT_VARIABLE clean_code
)
if(NOT clean_code EQUAL 0)
    message(FATAL_ERROR "check --format=json rejected a clean file")
endif()

string(JSON clean_count ERROR_VARIABLE json_error LENGTH "${clean_json}" diagnostics)
if(json_error)
    message(FATAL_ERROR "clean output is not JSON: ${json_error}\n${clean_json}")
endif()
json_get("${clean_json}" clean_errors errors)
if(NOT clean_count EQUAL 0 OR NOT clean_errors EQUAL 0)
    message(FATAL_ERROR "clean file produced ${clean_count} diagnostics and ${clean_errors} errors")
endif()

execute_process(
    COMMAND "${MOSAIC}" check --verify-each --format=json "${WORK_DIR}/good.mos"
    OUTPUT_VARIABLE verify_json
    RESULT_VARIABLE verify_code
)
if(NOT verify_code EQUAL 0)
    message(FATAL_ERROR "check --verify-each --format=json rejected a clean file")
endif()
string(JSON verify_count ERROR_VARIABLE json_error LENGTH "${verify_json}" diagnostics)
if(json_error OR NOT verify_count EQUAL 0)
    message(FATAL_ERROR "unexpected --verify-each JSON output: ${verify_json}")
endif()

execute_process(
    COMMAND "${MOSAIC}" check "${WORK_DIR}/bad.mos"
    OUTPUT_VARIABLE human_out
    ERROR_VARIABLE human_err
    RESULT_VARIABLE human_code
)
if(human_code EQUAL 0)
    message(FATAL_ERROR "human check accepted a file with a type error")
endif()
if(NOT human_out STREQUAL "")
    message(FATAL_ERROR "human check wrote diagnostics to stdout: ${human_out}")
endif()
string(FIND "${human_err}" "error[E-TYPE-MISMATCH]" human_pos)
if(human_pos EQUAL -1)
    message(FATAL_ERROR "human diagnostic changed: ${human_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" check --format=xml "${WORK_DIR}/good.mos"
    ERROR_VARIABLE sarif_err
    RESULT_VARIABLE sarif_code
)
if(sarif_code EQUAL 0)
    message(FATAL_ERROR "unsupported --format=xml was accepted")
endif()
string(FIND "${sarif_err}" "supported formats: human, json, sarif" sarif_pos)
if(sarif_pos EQUAL -1)
    message(FATAL_ERROR "missing format error: ${sarif_err}")
endif()
