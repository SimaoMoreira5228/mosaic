cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "demangle.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")

set(project "${WORK_DIR}/project")
file(WRITE "${project}/mosaic.toml" "[package]\nname = \"demangle_probe\"\n")
file(WRITE "${project}/src/main.mos"
    "module main;\nimport a.b;\n"
    "fn helper(x: i32) -> i32 { return x + 1; }\n"
    "fn helper_2(x: i32) -> i32 { return x + 2; }\n"
    "@export(\"c_total\") pub fn total() -> i32 { return helper(1) + helper_2(2) + b.answer(); }\n"
    "fn main() { print(total()); }\n")
file(WRITE "${project}/src/deep.mos" "module a.b;\npub fn answer() -> i32 { return 3; }\n")

execute_process(
    COMMAND "${MOSAIC}" emit-c -o "${WORK_DIR}/whole.c"
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE emit_out
    ERROR_VARIABLE emit_err
    RESULT_VARIABLE emit_code
)
if(NOT emit_code EQUAL 0)
    message(FATAL_ERROR "emit-c failed (${emit_code}): ${emit_err}${emit_out}")
endif()

file(READ "${WORK_DIR}/whole.c" source)

function(expect_demangle symbol expected)
    string(STRIP "${symbol}" symbol)
    if(symbol STREQUAL "")
        message(FATAL_ERROR "expected an internal symbol, found none")
    endif()

    execute_process(
        COMMAND "${MOSAIC}" demangle "${symbol}"
        OUTPUT_VARIABLE demangle_out
        ERROR_VARIABLE demangle_err
        RESULT_VARIABLE demangle_code
    )
    string(STRIP "${demangle_out}" demangle_out)
    if(NOT demangle_code EQUAL 0)
        message(FATAL_ERROR "demangle ${symbol} failed (${demangle_code}): ${demangle_err}")
    endif()
    if(NOT demangle_out MATCHES "^${expected} \\[sig=[0-9a-f]+ subst=[0-9a-f]+\\]$")
        message(FATAL_ERROR "demangle ${symbol} printed '${demangle_out}', expected '${expected}'")
    endif()
endfunction()

string(REGEX MATCH "_M1_4_main6_helper_[0-9A-Za-z_]+" helper_symbol "${source}")
expect_demangle("${helper_symbol}" "main::helper")

string(REGEX MATCH "_M1_4_main8_helper_2_[0-9A-Za-z_]+" helper_2_symbol "${source}")
expect_demangle("${helper_2_symbol}" "main::helper_2")

string(REGEX MATCH "_M2_1_a1_b6_answer_[0-9A-Za-z_]+" nested_symbol "${source}")
expect_demangle("${nested_symbol}" "a::b::answer")

string(FIND "${source}" "c_total(" export_at)
if(export_at EQUAL -1)
    message(FATAL_ERROR "exported symbol c_total was mangled away")
endif()

execute_process(
    COMMAND "${MOSAIC}" demangle
    OUTPUT_VARIABLE missing_out
    ERROR_VARIABLE missing_err
    RESULT_VARIABLE missing_code
)
if(missing_code EQUAL 0)
    message(FATAL_ERROR "demangle without a symbol should fail")
endif()
if(missing_err STREQUAL "")
    message(FATAL_ERROR "demangle without a symbol should explain the failure")
endif()

execute_process(
    COMMAND "${MOSAIC}" demangle _M1_4_main
    OUTPUT_VARIABLE malformed_out
    ERROR_VARIABLE malformed_err
    RESULT_VARIABLE malformed_code
)
if(malformed_code EQUAL 0)
    message(FATAL_ERROR "demangle of a truncated symbol should fail")
endif()
string(FIND "${malformed_err}" "is not a valid Mosaic symbol" malformed_at)
if(malformed_at EQUAL -1)
    message(FATAL_ERROR "demangle error was unclear: ${malformed_err}")
endif()

foreach(bad IN ITEMS "_M" "mo_main_helper_dead_beef" "_M2_4_util6_answer_dead_beef" "_M0_4_main")
    execute_process(
        COMMAND "${MOSAIC}" demangle "${bad}"
        OUTPUT_VARIABLE bad_out
        ERROR_VARIABLE bad_err
        RESULT_VARIABLE bad_code
    )
    if(bad_code EQUAL 0)
        message(FATAL_ERROR "demangle ${bad} should have failed")
    endif()
    string(FIND "${bad_err}" "is not a valid Mosaic symbol" bad_at)
    if(bad_at EQUAL -1)
        message(FATAL_ERROR "demangle ${bad} error was unclear: ${bad_err}")
    endif()
endforeach()
