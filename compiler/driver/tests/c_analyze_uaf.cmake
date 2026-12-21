cmake_minimum_required(VERSION 3.25)

set(uaf "${WORK_DIR}/uaf.c")
file(
    WRITE "${uaf}"
    [=[
#include <stdlib.h>

struct Node {
    int value;
    struct Node* next;
};

void consume(int* value);

void definite_use(void) {
    int* p = malloc(sizeof(int));
    free(p);
    *p = 1;
}

int potential_use(int cond) {
    int* p = malloc(sizeof(int));
    if (cond) {
        free(p);
    }
    *p = 1;
    return 0;
}

void use_before_release(void) {
    int* p = malloc(sizeof(int));
    *p = 1;
    free(p);
}

void reuse_after_release(void) {
    int* p = malloc(sizeof(int));
    free(p);
    p = malloc(sizeof(int));
    *p = 1;
    free(p);
}

void escaped_before_release(void) {
    int* p = malloc(sizeof(int));
    consume(p);
    free(p);
    *p = 1;
}

void subscript_use(void) {
    int* p = malloc(sizeof(int) * 2);
    free(p);
    p[0] = 1;
}

void member_use(void) {
    struct Node* node = malloc(sizeof(struct Node));
    free(node);
    node->value = 1;
}

int loop_use(int count) {
    int* p = malloc(sizeof(int));
    free(p);
    while (count > 0) {
        *p = count;
        --count;
    }
    return 0;
}

void self_assign_use(void) {
    struct Node* node = malloc(sizeof(struct Node));
    free(node);
    node = node->next;
}
]=]
)

execute_process(
    COMMAND "${MOSAIC}" c-analyze --format=json "${uaf}"
    OUTPUT_VARIABLE uaf_json
    ERROR_VARIABLE uaf_err
    RESULT_VARIABLE uaf_code
)
if(NOT uaf_code EQUAL 0)
    message(FATAL_ERROR "c-analyze uaf JSON failed: ${uaf_err}")
endif()

string(JSON uaf_findings ERROR_VARIABLE uaf_findings_error LENGTH "${uaf_json}" findings)
if(uaf_findings_error)
    message(FATAL_ERROR "missing uaf findings array: ${uaf_findings_error}\n${uaf_json}")
endif()

set(definite_total 0)
set(has_definite_uaf FALSE)
set(has_potential_uaf FALSE)
set(subscript_uaf FALSE)
set(member_uaf FALSE)
set(loop_uaf_count 0)
set(self_assign_uaf_count 0)
math(EXPR uaf_last "${uaf_findings} - 1")
foreach(index RANGE 0 ${uaf_last})
    json_get("${uaf_json}" uaf_function findings ${index} function)
    json_get("${uaf_json}" uaf_code findings ${index} code)
    json_get("${uaf_json}" uaf_evidence findings ${index} evidence)
    json_get("${uaf_json}" uaf_severity findings ${index} severity)
    json_get("${uaf_json}" uaf_line findings ${index} line)
    json_get("${uaf_json}" uaf_column findings ${index} column)

    if(uaf_line LESS 1 OR uaf_column LESS 1)
        message(FATAL_ERROR "uaf finding has no 1-based position\n${uaf_json}")
    endif()

    if(uaf_function STREQUAL "definite_use")
        math(EXPR definite_total "${definite_total} + 1")
        if(NOT uaf_code STREQUAL "CA102")
            message(FATAL_ERROR "definite_use should only report CA102, got ${uaf_code}")
        endif()
        if(NOT uaf_evidence STREQUAL "proved")
            message(FATAL_ERROR "definite_use should be proved, got ${uaf_evidence}")
        endif()
        if(NOT uaf_severity STREQUAL "error")
            message(FATAL_ERROR "definite_use should be an error, got ${uaf_severity}")
        endif()
        set(has_definite_uaf TRUE)
    elseif(uaf_function STREQUAL "potential_use")
        if(uaf_code STREQUAL "CA102")
            if(NOT uaf_evidence STREQUAL "potential")
                message(FATAL_ERROR "potential_use should be potential, got ${uaf_evidence}")
            endif()
            if(NOT uaf_severity STREQUAL "warning")
                message(FATAL_ERROR "potential_use should be a warning, got ${uaf_severity}")
            endif()
            set(has_potential_uaf TRUE)
        endif()
    elseif(uaf_function STREQUAL "subscript_use")
        if(NOT uaf_code STREQUAL "CA102")
            message(FATAL_ERROR "subscript_use should report CA102, got ${uaf_code}")
        endif()
        set(subscript_uaf TRUE)
    elseif(uaf_function STREQUAL "member_use")
        if(NOT uaf_code STREQUAL "CA102")
            message(FATAL_ERROR "member_use should report CA102, got ${uaf_code}")
        endif()
        set(member_uaf TRUE)
    elseif(uaf_function STREQUAL "loop_use")
        if(NOT uaf_code STREQUAL "CA102")
            message(FATAL_ERROR "loop_use should report CA102, got ${uaf_code}")
        endif()
        math(EXPR loop_uaf_count "${loop_uaf_count} + 1")
    elseif(uaf_function STREQUAL "self_assign_use")
        if(NOT uaf_code STREQUAL "CA102")
            message(FATAL_ERROR "self_assign_use should report CA102, got ${uaf_code}")
        endif()
        math(EXPR self_assign_uaf_count "${self_assign_uaf_count} + 1")
    elseif(
        uaf_function STREQUAL "use_before_release"
        OR uaf_function STREQUAL "reuse_after_release"
        OR uaf_function STREQUAL "escaped_before_release"
    )
        message(FATAL_ERROR "${uaf_function} should not report ${uaf_code}\n${uaf_json}")
    endif()
endforeach()

if(NOT definite_total EQUAL 1)
    message(FATAL_ERROR "definite_use should report exactly one finding, got ${definite_total}\n${uaf_json}")
endif()
if(NOT has_definite_uaf)
    message(FATAL_ERROR "definite_use did not report CA102\n${uaf_json}")
endif()
if(NOT has_potential_uaf)
    message(FATAL_ERROR "potential_use did not report a potential CA102\n${uaf_json}")
endif()
if(NOT subscript_uaf)
    message(FATAL_ERROR "subscript_use did not report CA102\n${uaf_json}")
endif()
if(NOT member_uaf)
    message(FATAL_ERROR "member_use did not report CA102\n${uaf_json}")
endif()
if(NOT loop_uaf_count EQUAL 1)
    message(FATAL_ERROR "loop_use should report CA102 exactly once, got ${loop_uaf_count}\n${uaf_json}")
endif()
if(NOT self_assign_uaf_count EQUAL 1)
    message(FATAL_ERROR "self_assign_use should report CA102 exactly once, got ${self_assign_uaf_count}\n${uaf_json}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-analyze "${uaf}"
    OUTPUT_VARIABLE uaf_human
    ERROR_VARIABLE uaf_human_err
    RESULT_VARIABLE uaf_human_code
)
if(NOT uaf_human_code EQUAL 0)
    message(FATAL_ERROR "c-analyze uaf human mode failed: ${uaf_human_err}")
endif()
string(FIND "${uaf_human}" "CA102" human_uaf)
string(FIND "${uaf_human}" "dereferenced after it is released" human_uaf_message)
if(human_uaf EQUAL -1 OR human_uaf_message EQUAL -1)
    message(FATAL_ERROR "human output does not name the use-after-free finding: ${uaf_human}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-analyze --format=sarif "${uaf}"
    OUTPUT_VARIABLE uaf_sarif
    ERROR_VARIABLE uaf_sarif_err
    RESULT_VARIABLE uaf_sarif_code
)
if(NOT uaf_sarif_code EQUAL 0)
    message(FATAL_ERROR "c-analyze uaf SARIF failed: ${uaf_sarif_err}")
endif()

string(JSON uaf_rule_count ERROR_VARIABLE uaf_rule_error
    LENGTH "${uaf_sarif}" runs 0 tool driver rules)
if(uaf_rule_error)
    message(FATAL_ERROR "SARIF uaf rules are missing: ${uaf_rule_error}\n${uaf_sarif}")
endif()
set(has_ca102_rule FALSE)
math(EXPR uaf_rule_last "${uaf_rule_count} - 1")
foreach(index RANGE 0 ${uaf_rule_last})
    json_get("${uaf_sarif}" uaf_rule runs 0 tool driver rules ${index} id)
    if(uaf_rule STREQUAL "CA102")
        set(has_ca102_rule TRUE)
    endif()
endforeach()
if(NOT has_ca102_rule)
    message(FATAL_ERROR "SARIF has no CA102 rule\n${uaf_sarif}")
endif()

string(JSON uaf_result_count ERROR_VARIABLE uaf_result_error
    LENGTH "${uaf_sarif}" runs 0 results)
if(uaf_result_error OR uaf_result_count LESS 1)
    message(FATAL_ERROR "SARIF uaf results are missing: ${uaf_result_error}\n${uaf_sarif}")
endif()
set(sarif_has_ca102 FALSE)
set(sarif_ca102_error FALSE)
math(EXPR uaf_result_last "${uaf_result_count} - 1")
foreach(index RANGE 0 ${uaf_result_last})
    json_get("${uaf_sarif}" uaf_result_rule runs 0 results ${index} ruleId)
    if(uaf_result_rule STREQUAL "CA102")
        json_get("${uaf_sarif}" uaf_result_level runs 0 results ${index} level)
        if(NOT uaf_result_level STREQUAL "error" AND NOT uaf_result_level STREQUAL "warning")
            message(FATAL_ERROR "CA102 SARIF level should be error or warning, got ${uaf_result_level}")
        endif()
        if(uaf_result_level STREQUAL "error")
            set(sarif_ca102_error TRUE)
        endif()
        set(sarif_has_ca102 TRUE)
    endif()
endforeach()
if(NOT sarif_has_ca102 OR NOT sarif_ca102_error)
    message(FATAL_ERROR "SARIF uaf results do not contain a proved CA102\n${uaf_sarif}")
endif()
