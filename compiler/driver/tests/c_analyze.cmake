cmake_minimum_required(VERSION 3.25)

file(MAKE_DIRECTORY "${WORK_DIR}")
set(source "${WORK_DIR}/sample.c")
file(
    WRITE "${source}"
    [=[
#include <stdlib.h>

struct Point {
    int x;
    int y;
};

enum Kind {
    KIND_A,
    KIND_B
};

static int global_value = 3;
#define ADD(a, b) ((a) + (b))

static int helper(int value) {
    return value + 1;
}

int simple(int value) {
    void* memory = malloc(sizeof(int));
    free(memory);
    return helper(value);
}

int indirect(int (*callback)(int), int value) {
    return callback(value);
}
]=]
)

function(json_get json out)
    string(JSON value ERROR_VARIABLE json_error GET "${json}" ${ARGN})
    if(json_error)
        message(FATAL_ERROR "invalid JSON or missing ${ARGN}: ${json_error}\n${json}")
    endif()
    set(${out} "${value}" PARENT_SCOPE)
endfunction()

execute_process(
    COMMAND "${MOSAIC}" c-analyze --format=json "${source}"
    OUTPUT_VARIABLE json
    ERROR_VARIABLE json_err
    RESULT_VARIABLE json_code
)
if(NOT json_code EQUAL 0)
    message(FATAL_ERROR "c-analyze --format=json failed: ${json_err}")
endif()

string(JSON function_count ERROR_VARIABLE json_error LENGTH "${json}" functions)
if(json_error)
    message(FATAL_ERROR "stdout is not a c-analyze JSON summary: ${json_error}\n${json}")
endif()

set(simple_tier "")
set(indirect_tier "")
if(function_count GREATER 0)
    math(EXPR last_function "${function_count} - 1")
    foreach(index RANGE 0 ${last_function})
        json_get("${json}" function_name functions ${index} name)
        if(function_name STREQUAL "simple")
            json_get("${json}" simple_tier functions ${index} tier)
            string(JSON callee_count ERROR_VARIABLE callee_error
                LENGTH "${json}" functions ${index} callees)
            if(callee_error)
                message(FATAL_ERROR "simple has no callees array: ${callee_error}")
            endif()
            set(callees "")
            if(callee_count GREATER 0)
                math(EXPR last_callee "${callee_count} - 1")
                foreach(callee_index RANGE 0 ${last_callee})
                    json_get("${json}" callee functions ${index} callees ${callee_index})
                    list(APPEND callees "${callee}")
                endforeach()
            endif()
            foreach(callee IN LISTS callees)
                if(callee STREQUAL "helper")
                    set(found_helper TRUE)
                endif()
            endforeach()
            string(JSON allocator_count ERROR_VARIABLE allocator_error
                LENGTH "${json}" functions ${index} allocators)
            if(allocator_error)
                message(FATAL_ERROR "simple has no allocators array: ${allocator_error}")
            endif()
            set(allocators "")
            if(allocator_count GREATER 0)
                math(EXPR last_allocator "${allocator_count} - 1")
                foreach(allocator_index RANGE 0 ${last_allocator})
                    json_get("${json}" allocator functions ${index} allocators ${allocator_index})
                    list(APPEND allocators "${allocator}")
                endforeach()
            endif()
            foreach(allocator IN LISTS allocators)
                if(allocator STREQUAL "malloc")
                    set(found_malloc TRUE)
                endif()
                if(allocator STREQUAL "free")
                    set(found_free TRUE)
                endif()
            endforeach()
        elseif(function_name STREQUAL "indirect")
            json_get("${json}" indirect_tier functions ${index} tier)
        endif()
    endforeach()
endif()

if(NOT simple_tier STREQUAL "A")
    message(FATAL_ERROR "simple should be tier A, got '${simple_tier}'\n${json}")
endif()
if(indirect_tier STREQUAL "A" OR indirect_tier STREQUAL "")
    message(FATAL_ERROR "indirect should not be tier A, got '${indirect_tier}'\n${json}")
endif()
if(NOT found_helper)
    message(FATAL_ERROR "simple does not list helper as a direct callee\n${json}")
endif()
if(NOT found_malloc OR NOT found_free)
    message(FATAL_ERROR "simple does not list malloc and free as allocators\n${json}")
endif()

string(JSON macro_count ERROR_VARIABLE macro_error LENGTH "${json}" macros)
if(macro_error)
    message(FATAL_ERROR "missing macros array: ${macro_error}")
endif()
set(found_macro FALSE)
if(macro_count GREATER 0)
    math(EXPR last_macro "${macro_count} - 1")
    foreach(index RANGE 0 ${last_macro})
        json_get("${json}" macro_name macros ${index} name)
        if(macro_name STREQUAL "ADD")
            json_get("${json}" macro_function_like macros ${index} function_like)
            if(macro_function_like)
                set(found_macro TRUE)
            endif()
        endif()
    endforeach()
endif()
if(NOT found_macro)
    message(FATAL_ERROR "ADD is not listed as a function-like macro\n${json}")
endif()

if(NOT json MATCHES "\"name\": \"global_value\"")
    message(FATAL_ERROR "global_value is missing\n${json}")
endif()
if(NOT json MATCHES "\"name\": \"Point\", \"complete\": true")
    message(FATAL_ERROR "complete struct Point is missing\n${json}")
endif()

string(JSON sample_finding_count ERROR_VARIABLE sample_finding_error LENGTH "${json}" findings)
if(sample_finding_error)
    message(FATAL_ERROR "missing findings array: ${sample_finding_error}\n${json}")
endif()
if(NOT sample_finding_count EQUAL 0)
    message(FATAL_ERROR "a freed pointer should not be reported, got ${sample_finding_count}\n${json}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-analyze "${source}"
    OUTPUT_VARIABLE human
    ERROR_VARIABLE human_err
    RESULT_VARIABLE human_code
)
if(NOT human_code EQUAL 0)
    message(FATAL_ERROR "c-analyze human mode failed: ${human_err}")
endif()
string(FIND "${human}" "[tier A]" tier_position)
if(tier_position EQUAL -1)
    message(FATAL_ERROR "human output has no tier marker: ${human}")
endif()
string(FIND "${human}" "allocators: free, malloc" allocator_position)
if(allocator_position EQUAL -1)
    message(FATAL_ERROR "human output has no allocator line: ${human}")
endif()

set(ownership "${WORK_DIR}/ownership.c")
file(
    WRITE "${ownership}"
    [=[
#include <stdlib.h>

void consume(int* value);

int leak_value(void) {
    int* p = malloc(sizeof(int));
    *p = 1;
    return *p;
}

void double_release(void) {
    int* p = malloc(sizeof(int));
    free(p);
    free(p);
}

void release_once(void) {
    int* p = malloc(sizeof(int));
    free(p);
}

int* return_pointer(void) {
    int* p = malloc(sizeof(int));
    return p;
}

void pass_pointer(void) {
    int* p = malloc(sizeof(int));
    consume(p);
}

int conditional_release(int cond) {
    int* p = malloc(sizeof(int));
    if (cond) {
        free(p);
    }
    return 0;
}
]=]
)

execute_process(
    COMMAND "${MOSAIC}" c-analyze --format=json "${ownership}"
    OUTPUT_VARIABLE ownership_json
    ERROR_VARIABLE ownership_err
    RESULT_VARIABLE ownership_code
)
if(NOT ownership_code EQUAL 0)
    message(FATAL_ERROR "c-analyze ownership JSON failed: ${ownership_err}")
endif()

string(JSON ownership_findings ERROR_VARIABLE ownership_findings_error
    LENGTH "${ownership_json}" findings)
if(ownership_findings_error)
    message(FATAL_ERROR "missing findings array: ${ownership_findings_error}\n${ownership_json}")
endif()
if(ownership_findings LESS 3)
    message(FATAL_ERROR "expected at least 3 ownership findings, got ${ownership_findings}\n${ownership_json}")
endif()

set(has_leak FALSE)
set(has_double_free FALSE)
set(has_potential_leak FALSE)
math(EXPR ownership_last "${ownership_findings} - 1")
foreach(index RANGE 0 ${ownership_last})
    json_get("${ownership_json}" finding_function findings ${index} function)
    json_get("${ownership_json}" finding_code findings ${index} code)
    json_get("${ownership_json}" finding_evidence findings ${index} evidence)
    json_get("${ownership_json}" finding_severity findings ${index} severity)
    json_get("${ownership_json}" finding_line findings ${index} line)
    json_get("${ownership_json}" finding_column findings ${index} column)
    json_get("${ownership_json}" finding_file findings ${index} file)
    json_get("${ownership_json}" finding_message findings ${index} message)

    if(finding_line LESS 1 OR finding_column LESS 1)
        message(FATAL_ERROR "finding has no 1-based position\n${ownership_json}")
    endif()
    string(FIND "${finding_file}" "ownership.c" finding_path)
    if(finding_path EQUAL -1)
        message(FATAL_ERROR "finding has the wrong file: ${finding_file}")
    endif()
    if(finding_message STREQUAL "")
        message(FATAL_ERROR "finding has no message\n${ownership_json}")
    endif()

    if(finding_function STREQUAL "leak_value")
        if(NOT finding_code STREQUAL "CA100")
            message(FATAL_ERROR "leak_value should report CA100, got ${finding_code}")
        endif()
        if(NOT finding_evidence STREQUAL "proved")
            message(FATAL_ERROR "leak_value should be proved, got ${finding_evidence}")
        endif()
        set(has_leak TRUE)
    elseif(finding_function STREQUAL "double_release")
        if(NOT finding_code STREQUAL "CA101")
            message(FATAL_ERROR "double_release should report CA101, got ${finding_code}")
        endif()
        if(NOT finding_severity STREQUAL "error")
            message(FATAL_ERROR "double free should be an error, got ${finding_severity}")
        endif()
        set(has_double_free TRUE)
    elseif(finding_function STREQUAL "conditional_release")
        if(NOT finding_code STREQUAL "CA100")
            message(FATAL_ERROR "conditional_release should report CA100, got ${finding_code}")
        endif()
        if(NOT finding_evidence STREQUAL "potential")
            message(FATAL_ERROR "conditional_release should be potential, got ${finding_evidence}")
        endif()
        set(has_potential_leak TRUE)
    elseif(
        finding_function STREQUAL "release_once"
        OR finding_function STREQUAL "return_pointer"
        OR finding_function STREQUAL "pass_pointer"
    )
        message(FATAL_ERROR "${finding_function} should not report ${finding_code}\n${ownership_json}")
    endif()
endforeach()

if(NOT has_leak)
    message(FATAL_ERROR "leak_value did not report CA100\n${ownership_json}")
endif()
if(NOT has_double_free)
    message(FATAL_ERROR "double_release did not report CA101\n${ownership_json}")
endif()
if(NOT has_potential_leak)
    message(FATAL_ERROR "conditional_release did not report a potential CA100\n${ownership_json}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-analyze "${ownership}"
    OUTPUT_VARIABLE ownership_human
    ERROR_VARIABLE ownership_human_err
    RESULT_VARIABLE ownership_human_code
)
if(NOT ownership_human_code EQUAL 0)
    message(FATAL_ERROR "c-analyze ownership human mode failed: ${ownership_human_err}")
endif()
string(FIND "${ownership_human}" "CA100" human_leak)
string(FIND "${ownership_human}" "CA101" human_double_free)
string(FIND "${ownership_human}" "potential" human_potential)
if(human_leak EQUAL -1 OR human_double_free EQUAL -1 OR human_potential EQUAL -1)
    message(FATAL_ERROR "human output does not name the ownership findings: ${ownership_human}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-analyze --format=sarif "${ownership}"
    OUTPUT_VARIABLE ownership_sarif
    ERROR_VARIABLE ownership_sarif_err
    RESULT_VARIABLE ownership_sarif_code
)
if(NOT ownership_sarif_code EQUAL 0)
    message(FATAL_ERROR "c-analyze ownership SARIF failed: ${ownership_sarif_err}")
endif()

string(JSON ownership_rule_count ERROR_VARIABLE ownership_rule_error
    LENGTH "${ownership_sarif}" runs 0 tool driver rules)
if(ownership_rule_error OR ownership_rule_count LESS 3)
    message(FATAL_ERROR "SARIF ownership rules are missing: ${ownership_rule_error}\n${ownership_sarif}")
endif()
set(has_ca100_rule FALSE)
set(has_ca101_rule FALSE)
math(EXPR ownership_rule_last "${ownership_rule_count} - 1")
foreach(index RANGE 0 ${ownership_rule_last})
    json_get("${ownership_sarif}" ownership_rule runs 0 tool driver rules ${index} id)
    if(ownership_rule STREQUAL "CA100")
        set(has_ca100_rule TRUE)
    elseif(ownership_rule STREQUAL "CA101")
        set(has_ca101_rule TRUE)
    endif()
endforeach()
if(NOT has_ca100_rule OR NOT has_ca101_rule)
    message(FATAL_ERROR "SARIF has no CA100/CA101 rules\n${ownership_sarif}")
endif()

string(JSON ownership_result_count ERROR_VARIABLE ownership_result_error
    LENGTH "${ownership_sarif}" runs 0 results)
if(ownership_result_error OR ownership_result_count LESS 3)
    message(FATAL_ERROR "SARIF ownership results are missing: ${ownership_result_error}\n${ownership_sarif}")
endif()
set(sarif_has_leak FALSE)
set(sarif_has_double_free FALSE)
math(EXPR ownership_result_last "${ownership_result_count} - 1")
foreach(index RANGE 0 ${ownership_result_last})
    json_get("${ownership_sarif}" ownership_result_rule runs 0 results ${index} ruleId)
    json_get("${ownership_sarif}" ownership_result_level runs 0 results ${index} level)
    json_get("${ownership_sarif}" ownership_result_file
        runs 0 results ${index} locations 0 physicalLocation artifactLocation uri)
    json_get("${ownership_sarif}" ownership_result_line
        runs 0 results ${index} locations 0 physicalLocation region startLine)
    string(FIND "${ownership_result_file}" "ownership.c" ownership_result_path)
    if(ownership_result_path EQUAL -1 OR ownership_result_line LESS 1)
        message(FATAL_ERROR "SARIF ownership location is incomplete\n${ownership_sarif}")
    endif()
    if(ownership_result_rule STREQUAL "CA100")
        if(NOT ownership_result_level STREQUAL "warning")
            message(FATAL_ERROR "CA100 SARIF level should be warning, got ${ownership_result_level}")
        endif()
        set(sarif_has_leak TRUE)
    elseif(ownership_result_rule STREQUAL "CA101")
        if(NOT ownership_result_level STREQUAL "error")
            message(FATAL_ERROR "CA101 SARIF level should be error, got ${ownership_result_level}")
        endif()
        set(sarif_has_double_free TRUE)
    endif()
endforeach()
if(NOT sarif_has_leak OR NOT sarif_has_double_free)
    message(FATAL_ERROR "SARIF ownership results do not contain CA100 and CA101\n${ownership_sarif}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-analyze --format=json "${WORK_DIR}/missing.c"
    OUTPUT_VARIABLE missing_out
    ERROR_VARIABLE missing_err
    RESULT_VARIABLE missing_code
)
if(missing_code EQUAL 0)
    message(FATAL_ERROR "c-analyze accepted a missing file")
endif()
string(FIND "${missing_err}" "error:" error_position)
string(FIND "${missing_err}" "missing.c" path_position)
if(error_position EQUAL -1 OR path_position EQUAL -1)
    message(FATAL_ERROR "missing file diagnostic is unclear: ${missing_err}")
endif()

set(broken "${WORK_DIR}/broken.c")
file(WRITE "${broken}" "int broken( {\n")
execute_process(
    COMMAND "${MOSAIC}" c-analyze --format=json "${broken}"
    OUTPUT_VARIABLE broken_out
    ERROR_VARIABLE broken_err
    RESULT_VARIABLE broken_code
)
if(broken_code EQUAL 0)
    message(FATAL_ERROR "c-analyze accepted a file that does not parse")
endif()
string(FIND "${broken_err}" "error:" broken_position)
if(broken_position EQUAL -1)
    message(FATAL_ERROR "parse failure diagnostic is unclear: ${broken_err}")
endif()

set(project "${WORK_DIR}/compdb")
set(include_dir "${project}/include dir")
file(MAKE_DIRECTORY "${include_dir}")
file(WRITE "${include_dir}/value.h" "#define HEADER_VALUE 5\n")
set(compdb_source "${project}/sample.c")
file(
    WRITE "${compdb_source}"
    [=[
#include "value.h"

#ifdef VALUE
int configured(void) {
    return VALUE + HEADER_VALUE;
}
#warning "compdb diagnostic marker"
#endif
]=]
)
set(compdb_extra "${project}/extra.c")
file(
    WRITE "${compdb_extra}"
    [=[
#include "value.h"

int extra(void) {
    return VALUE + HEADER_VALUE;
}
]=]
)

set(compdb "${project}/compile_commands.json")
set(compdb_text [=[
[
  {
    "directory": "__PROJECT__",
    "file": "sample.c",
    "arguments": ["clang", "-std=c11", "-I__INCLUDE__", "-DVALUE=7", "-c", "sample.c", "-o", "sample.o"]
  },
  {
    "directory": "__PROJECT__",
    "file": "sample.c",
    "arguments": ["clang", "-std=c11", "-I__INCLUDE__", "-DVALUE=7", "-c", "sample.c"]
  },
  {
    "directory": "__PROJECT__",
    "file": "extra.c",
    "command": "clang -std=c11 -I '__INCLUDE__' -DVALUE=7 -c 'extra.c' -o 'extra.o'"
  }
]
]=])
string(REPLACE "__PROJECT__" "${project}" compdb_text "${compdb_text}")
string(REPLACE "__INCLUDE__" "${include_dir}" compdb_text "${compdb_text}")
file(WRITE "${compdb}" "${compdb_text}")

execute_process(
    COMMAND "${MOSAIC}" c-analyze --format=json --compdb "${compdb}"
    OUTPUT_VARIABLE compdb_json
    ERROR_VARIABLE compdb_err
    RESULT_VARIABLE compdb_code
)
if(NOT compdb_code EQUAL 0)
    message(FATAL_ERROR "c-analyze compilation database failed: ${compdb_err}")
endif()

string(JSON compdb_count ERROR_VARIABLE compdb_error LENGTH "${compdb_json}")
if(compdb_error)
    message(FATAL_ERROR "compilation database output is not a JSON array: ${compdb_error}\n${compdb_json}")
endif()
if(NOT compdb_count EQUAL 2)
    message(FATAL_ERROR "compilation database should deduplicate to 2 units, got ${compdb_count}\n${compdb_json}")
endif()

json_get("${compdb_json}" compdb_path 0 path)
string(FIND "${compdb_path}" "compdb/sample.c" compdb_path_position)
if(compdb_path_position EQUAL -1)
    message(FATAL_ERROR "compilation database summary has the wrong path: ${compdb_path}")
endif()

set(found_configured FALSE)
set(found_extra FALSE)
math(EXPR compdb_last "${compdb_count} - 1")
foreach(unit RANGE 0 ${compdb_last})
    string(JSON unit_functions ERROR_VARIABLE unit_error LENGTH "${compdb_json}" ${unit} functions)
    if(unit_error)
        message(FATAL_ERROR "unit ${unit} has no functions array: ${unit_error}")
    endif()
    if(unit_functions GREATER 0)
        math(EXPR unit_last "${unit_functions} - 1")
        foreach(function_index RANGE 0 ${unit_last})
            json_get("${compdb_json}" unit_function ${unit} functions ${function_index} name)
            if(unit_function STREQUAL "configured")
                set(found_configured TRUE)
            endif()
            if(unit_function STREQUAL "extra")
                set(found_extra TRUE)
            endif()
        endforeach()
    endif()
endforeach()
if(NOT found_configured)
    message(FATAL_ERROR "-DVALUE=7 was not applied from the compilation database\n${compdb_json}")
endif()
if(NOT found_extra)
    message(FATAL_ERROR "the shell-split command entry was not analyzed\n${compdb_json}")
endif()

string(JSON compdb_diagnostic_count ERROR_VARIABLE compdb_diagnostic_error
    LENGTH "${compdb_json}" 0 diagnostics)
if(compdb_diagnostic_error OR compdb_diagnostic_count LESS 1)
    message(FATAL_ERROR "structured diagnostics are missing: ${compdb_diagnostic_error}\n${compdb_json}")
endif()
json_get("${compdb_json}" compdb_diagnostic_severity 0 diagnostics 0 severity)
if(NOT compdb_diagnostic_severity STREQUAL "warning")
    message(FATAL_ERROR "expected a warning diagnostic, got '${compdb_diagnostic_severity}'")
endif()
json_get("${compdb_json}" compdb_diagnostic_file 0 diagnostics 0 file)
string(FIND "${compdb_diagnostic_file}" "sample.c" compdb_diagnostic_path)
if(compdb_diagnostic_path EQUAL -1)
    message(FATAL_ERROR "structured diagnostic has the wrong file: ${compdb_diagnostic_file}")
endif()
json_get("${compdb_json}" compdb_diagnostic_line 0 diagnostics 0 line)
if(compdb_diagnostic_line LESS 1)
    message(FATAL_ERROR "structured diagnostic has no 1-based line: ${compdb_diagnostic_line}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-analyze --format=sarif "${compdb}"
    OUTPUT_VARIABLE sarif
    ERROR_VARIABLE sarif_err
    RESULT_VARIABLE sarif_code
)
if(NOT sarif_code EQUAL 0)
    message(FATAL_ERROR "c-analyze --format=sarif failed: ${sarif_err}")
endif()
string(JSON sarif_run_count ERROR_VARIABLE sarif_error LENGTH "${sarif}" runs)
if(sarif_error OR NOT sarif_run_count EQUAL 1)
    message(FATAL_ERROR "SARIF should have one run: ${sarif_error}\n${sarif}")
endif()
json_get("${sarif}" sarif_rule runs 0 tool driver rules 0 id)
if(NOT sarif_rule STREQUAL "CA000")
    message(FATAL_ERROR "SARIF rule is not CA000: ${sarif_rule}\n${sarif}")
endif()
string(JSON sarif_result_count ERROR_VARIABLE sarif_result_error LENGTH "${sarif}" runs 0 results)
if(sarif_result_error OR sarif_result_count LESS 1)
    message(FATAL_ERROR "SARIF has no results: ${sarif_result_error}\n${sarif}")
endif()

set(found_marker FALSE)
math(EXPR sarif_last "${sarif_result_count} - 1")
foreach(result_index RANGE 0 ${sarif_last})
    json_get("${sarif}" sarif_message runs 0 results ${result_index} message text)
    string(FIND "${sarif_message}" "compdb diagnostic marker" marker_position)
    if(NOT marker_position EQUAL -1)
        set(found_marker TRUE)
    endif()
    json_get("${sarif}" sarif_level runs 0 results ${result_index} level)
    if(NOT sarif_level STREQUAL "warning")
        message(FATAL_ERROR "unexpected SARIF level '${sarif_level}'")
    endif()
    json_get("${sarif}" sarif_location runs 0 results ${result_index} locations 0 physicalLocation artifactLocation uri)
    string(FIND "${sarif_location}" "sample.c" sarif_location_position)
    if(sarif_location_position EQUAL -1)
        message(FATAL_ERROR "SARIF location has the wrong file: ${sarif_location}")
    endif()
    json_get("${sarif}" sarif_line runs 0 results ${result_index} locations 0 physicalLocation region startLine)
    if(sarif_line LESS 1)
        message(FATAL_ERROR "SARIF location has no 1-based line: ${sarif_line}")
    endif()
endforeach()
if(NOT found_marker)
    message(FATAL_ERROR "SARIF has no result for the #warning diagnostic\n${sarif}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-analyze --compdb "${compdb}" "${compdb_source}"
    OUTPUT_VARIABLE mixed_out
    ERROR_VARIABLE mixed_err
    RESULT_VARIABLE mixed_code
)
if(mixed_code EQUAL 0)
    message(FATAL_ERROR "c-analyze mixed --compdb with direct files")
endif()
string(FIND "${mixed_err}" "cannot combine" mixed_position)
if(mixed_position EQUAL -1)
    message(FATAL_ERROR "mixing --compdb and direct files is unclear: ${mixed_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-analyze --compdb "${project}/missing_compile_commands.json"
    OUTPUT_VARIABLE missing_db_out
    ERROR_VARIABLE missing_db_err
    RESULT_VARIABLE missing_db_code
)
if(missing_db_code EQUAL 0)
    message(FATAL_ERROR "c-analyze accepted a missing compilation database")
endif()
string(FIND "${missing_db_err}" "cannot read compilation database" missing_db_position)
if(missing_db_position EQUAL -1)
    message(FATAL_ERROR "missing compilation database error is unclear: ${missing_db_err}")
endif()

set(empty_compdb "${project}/empty_compile_commands.json")
file(WRITE "${empty_compdb}" "[]\n")
execute_process(
    COMMAND "${MOSAIC}" c-analyze --format=json --compdb "${empty_compdb}"
    OUTPUT_VARIABLE empty_db_out
    ERROR_VARIABLE empty_db_err
    RESULT_VARIABLE empty_db_code
)
if(empty_db_code EQUAL 0)
    message(FATAL_ERROR "c-analyze accepted an empty compilation database")
endif()
string(FIND "${empty_db_err}" "has no entries" empty_db_position)
if(empty_db_position EQUAL -1)
    message(FATAL_ERROR "empty compilation database error is unclear: ${empty_db_err}")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/c_analyze_uaf.cmake")
