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
    COMMAND "${MOSAIC}" check --format=sarif "${WORK_DIR}/bad.mos"
    OUTPUT_VARIABLE sarif
    ERROR_VARIABLE sarif_err
    RESULT_VARIABLE sarif_code
)
if(sarif_code EQUAL 0)
    message(FATAL_ERROR "check --format=sarif accepted a file with a type error")
endif()

string(JSON run_count ERROR_VARIABLE json_error LENGTH "${sarif}" runs)
if(json_error)
    message(FATAL_ERROR "stdout is not a SARIF object: ${json_error}\n${sarif}")
endif()
if(NOT run_count EQUAL 1)
    message(FATAL_ERROR "expected 1 SARIF run, got ${run_count}\n${sarif}")
endif()

json_get("${sarif}" sarif_version version)
json_get("${sarif}" sarif_schema "$schema")
json_get("${sarif}" tool_name runs 0 tool driver name)
json_get("${sarif}" tool_version runs 0 tool driver version)
string(JSON rule_count ERROR_VARIABLE json_error LENGTH "${sarif}" runs 0 tool driver rules)
if(json_error)
    message(FATAL_ERROR "missing tool.driver.rules: ${json_error}\n${sarif}")
endif()
json_get("${sarif}" rule_id runs 0 tool driver rules 0 id)
string(JSON result_count ERROR_VARIABLE json_error LENGTH "${sarif}" runs 0 results)
if(json_error)
    message(FATAL_ERROR "missing results array: ${json_error}\n${sarif}")
endif()
json_get("${sarif}" result_rule runs 0 results 0 ruleId)
json_get("${sarif}" result_index runs 0 results 0 ruleIndex)
json_get("${sarif}" result_level runs 0 results 0 level)
json_get("${sarif}" result_message runs 0 results 0 message text)
string(JSON location_count ERROR_VARIABLE json_error LENGTH "${sarif}" runs 0 results 0 locations)
if(json_error)
    message(FATAL_ERROR "missing result locations: ${json_error}\n${sarif}")
endif()
json_get("${sarif}" uri runs 0 results 0 locations 0 physicalLocation artifactLocation uri)
json_get("${sarif}" start_line runs 0 results 0 locations 0 physicalLocation region startLine)
json_get("${sarif}" start_column runs 0 results 0 locations 0 physicalLocation region startColumn)
json_get("${sarif}" end_line runs 0 results 0 locations 0 physicalLocation region endLine)
json_get("${sarif}" end_column runs 0 results 0 locations 0 physicalLocation region endColumn)

if(NOT sarif_version STREQUAL "2.1.0")
    message(FATAL_ERROR "unexpected SARIF version '${sarif_version}'")
endif()
if(sarif_schema STREQUAL "")
    message(FATAL_ERROR "empty SARIF \$schema")
endif()
if(NOT tool_name STREQUAL "mosaic")
    message(FATAL_ERROR "unexpected tool name '${tool_name}'")
endif()
if(tool_version STREQUAL "")
    message(FATAL_ERROR "empty tool version")
endif()
if(NOT rule_count EQUAL 1)
    message(FATAL_ERROR "expected 1 unique rule, got ${rule_count}\n${sarif}")
endif()
if(NOT rule_id STREQUAL "E-TYPE-MISMATCH")
    message(FATAL_ERROR "unexpected rule id '${rule_id}'")
endif()
if(NOT result_count EQUAL 1)
    message(FATAL_ERROR "expected 1 result, got ${result_count}\n${sarif}")
endif()
if(NOT result_rule STREQUAL "E-TYPE-MISMATCH")
    message(FATAL_ERROR "unexpected result rule '${result_rule}'")
endif()
if(NOT result_index EQUAL 0)
    message(FATAL_ERROR "unexpected rule index ${result_index}")
endif()
if(NOT result_level STREQUAL "error")
    message(FATAL_ERROR "unexpected result level '${result_level}'")
endif()
if(result_message STREQUAL "")
    message(FATAL_ERROR "empty result message")
endif()
if(NOT location_count EQUAL 1)
    message(FATAL_ERROR "expected 1 primary location, got ${location_count}")
endif()
if(NOT uri MATCHES "bad\\.mos$")
    message(FATAL_ERROR "unexpected artifact uri '${uri}'")
endif()
if(NOT start_line EQUAL 2 OR NOT start_column EQUAL 12)
    message(FATAL_ERROR "unexpected start ${start_line}:${start_column}")
endif()
if(NOT end_line EQUAL 2 OR NOT end_column EQUAL 13)
    message(FATAL_ERROR "unexpected end ${end_line}:${end_column}")
endif()

# No structured fixes exist, so no fixes payload may be invented.
string(JSON no_fixes ERROR_VARIABLE fix_error GET "${sarif}" runs 0 results 0 fixes)
if(NOT fix_error)
    message(FATAL_ERROR "SARIF result carries an invented fixes payload")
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
    COMMAND "${MOSAIC}" check --format=sarif "${WORK_DIR}/fix.mos"
    OUTPUT_VARIABLE fix_sarif
    RESULT_VARIABLE fix_code
)
if(fix_code EQUAL 0)
    message(FATAL_ERROR "check --format=sarif accepted an exported plain struct")
endif()

json_get("${fix_sarif}" fix_rule runs 0 results 0 ruleId)
string(JSON fix_count ERROR_VARIABLE json_error LENGTH "${fix_sarif}" runs 0 results 0 fixes)
if(json_error)
    message(FATAL_ERROR "missing SARIF fixes: ${json_error}\n${fix_sarif}")
endif()
json_get("${fix_sarif}" fix_description runs 0 results 0 fixes 0 description text)
string(JSON fix_change_count ERROR_VARIABLE json_error
    LENGTH "${fix_sarif}" runs 0 results 0 fixes 0 artifactChanges
)
if(json_error)
    message(FATAL_ERROR "missing artifactChanges: ${json_error}\n${fix_sarif}")
endif()
json_get("${fix_sarif}" fix_uri
    runs 0 results 0 fixes 0 artifactChanges 0 artifactLocation uri
)
string(JSON fix_replacement_count ERROR_VARIABLE json_error
    LENGTH "${fix_sarif}" runs 0 results 0 fixes 0 artifactChanges 0 replacements
)
if(json_error)
    message(FATAL_ERROR "missing replacements: ${json_error}\n${fix_sarif}")
endif()
json_get("${fix_sarif}" fix_start_line
    runs 0 results 0 fixes 0 artifactChanges 0 replacements 0 deletedRegion startLine
)
json_get("${fix_sarif}" fix_start_column
    runs 0 results 0 fixes 0 artifactChanges 0 replacements 0 deletedRegion startColumn
)
json_get("${fix_sarif}" fix_end_line
    runs 0 results 0 fixes 0 artifactChanges 0 replacements 0 deletedRegion endLine
)
json_get("${fix_sarif}" fix_end_column
    runs 0 results 0 fixes 0 artifactChanges 0 replacements 0 deletedRegion endColumn
)
json_get("${fix_sarif}" fix_text
    runs 0 results 0 fixes 0 artifactChanges 0 replacements 0 insertedContent text
)

if(NOT fix_rule STREQUAL "E-TYPE-EXPORT")
    message(FATAL_ERROR "unexpected fix rule '${fix_rule}'")
endif()
if(NOT fix_count EQUAL 1 OR NOT fix_change_count EQUAL 1 OR NOT fix_replacement_count EQUAL 1)
    message(FATAL_ERROR "expected one fix, change and replacement, got ${fix_count}/${fix_change_count}/${fix_replacement_count}")
endif()
if(NOT fix_description STREQUAL "add @repr(C)")
    message(FATAL_ERROR "unexpected fix description '${fix_description}'")
endif()
if(NOT fix_uri MATCHES "fix\\.mos$")
    message(FATAL_ERROR "unexpected fix uri '${fix_uri}'")
endif()
if(NOT fix_start_line EQUAL 1 OR NOT fix_start_column EQUAL 1)
    message(FATAL_ERROR "unexpected fix start ${fix_start_line}:${fix_start_column}")
endif()
if(NOT fix_end_line EQUAL 1 OR NOT fix_end_column EQUAL 1)
    message(FATAL_ERROR "unexpected fix end ${fix_end_line}:${fix_end_column}")
endif()
string(ASCII 10 newline)
string(LENGTH "${fix_text}" fix_text_length)
string(SUBSTRING "${fix_text}" 0 8 fix_text_body)
string(SUBSTRING "${fix_text}" 8 1 fix_text_last)
if(NOT fix_text_length EQUAL 9 OR NOT fix_text_body STREQUAL "@repr(C)" OR
    NOT fix_text_last STREQUAL "${newline}")
    message(FATAL_ERROR "unexpected inserted content '${fix_text}'")
endif()

execute_process(
    COMMAND "${MOSAIC}" check --format=sarif "${WORK_DIR}/duplicate.mos"
    OUTPUT_VARIABLE duplicate_sarif
    RESULT_VARIABLE duplicate_code
)
if(duplicate_code EQUAL 0)
    message(FATAL_ERROR "check --format=sarif accepted a duplicate definition")
endif()

json_get("${duplicate_sarif}" duplicate_rule runs 0 results 0 ruleId)
string(JSON duplicate_results ERROR_VARIABLE json_error LENGTH "${duplicate_sarif}" runs 0 results)
if(json_error)
    message(FATAL_ERROR "invalid duplicate results: ${json_error}")
endif()
string(JSON duplicate_rules ERROR_VARIABLE json_error LENGTH "${duplicate_sarif}" runs 0 tool driver rules)
if(json_error)
    message(FATAL_ERROR "invalid duplicate rules: ${json_error}")
endif()
string(JSON related_count ERROR_VARIABLE json_error
    LENGTH "${duplicate_sarif}" runs 0 results 0 relatedLocations
)
if(json_error)
    message(FATAL_ERROR "missing relatedLocations for notes: ${json_error}\n${duplicate_sarif}")
endif()
json_get("${duplicate_sarif}" related_id runs 0 results 0 relatedLocations 0 id)
json_get("${duplicate_sarif}" related_message runs 0 results 0 relatedLocations 0 message text)
json_get("${duplicate_sarif}" related_line
    runs 0 results 0 relatedLocations 0 physicalLocation region startLine
)
json_get("${duplicate_sarif}" related_uri
    runs 0 results 0 relatedLocations 0 physicalLocation artifactLocation uri
)

if(NOT duplicate_rule STREQUAL "E-RESOLVE-DUPLICATE")
    message(FATAL_ERROR "unexpected duplicate rule '${duplicate_rule}'")
endif()
if(NOT duplicate_results EQUAL 1)
    message(FATAL_ERROR "expected notes to stay out of results, got ${duplicate_results} results")
endif()
if(NOT duplicate_rules EQUAL 1)
    message(FATAL_ERROR "expected only result codes as rules, got ${duplicate_rules}")
endif()
if(NOT related_count EQUAL 1)
    message(FATAL_ERROR "expected one related location, got ${related_count}")
endif()
if(NOT related_id EQUAL 1)
    message(FATAL_ERROR "unexpected related location id ${related_id}")
endif()
if(NOT related_message STREQUAL "first defined here")
    message(FATAL_ERROR "unexpected related message '${related_message}'")
endif()
if(NOT related_line EQUAL 1)
    message(FATAL_ERROR "expected the related location on line 1, got ${related_line}")
endif()
if(NOT related_uri MATCHES "duplicate\\.mos$")
    message(FATAL_ERROR "unexpected related uri '${related_uri}'")
endif()

execute_process(
    COMMAND "${MOSAIC}" check --format=sarif "${WORK_DIR}/good.mos"
    OUTPUT_VARIABLE clean_sarif
    RESULT_VARIABLE clean_code
)
if(NOT clean_code EQUAL 0)
    message(FATAL_ERROR "check --format=sarif rejected a clean file")
endif()

string(JSON clean_results ERROR_VARIABLE json_error LENGTH "${clean_sarif}" runs 0 results)
if(json_error)
    message(FATAL_ERROR "clean output is not SARIF: ${json_error}\n${clean_sarif}")
endif()
string(JSON clean_rules ERROR_VARIABLE json_error LENGTH "${clean_sarif}" runs 0 tool driver rules)
if(json_error)
    message(FATAL_ERROR "clean output is missing rules: ${json_error}\n${clean_sarif}")
endif()
json_get("${clean_sarif}" clean_version version)
if(NOT clean_results EQUAL 0 OR NOT clean_rules EQUAL 0)
    message(FATAL_ERROR "clean file produced ${clean_results} results and ${clean_rules} rules")
endif()
if(NOT clean_version STREQUAL "2.1.0")
    message(FATAL_ERROR "unexpected clean SARIF version '${clean_version}'")
endif()
