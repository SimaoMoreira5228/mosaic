cmake_minimum_required(VERSION 3.25)

foreach(required RUNNER PROGRAM EXPECTED)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "run_golden.cmake needs -D${required}=...")
    endif()
endforeach()

separate_arguments(runner_args NATIVE_COMMAND "${RUNNER_ARGS}")

execute_process(
    COMMAND ${RUNNER} ${runner_args} ${PROGRAM}
    OUTPUT_VARIABLE actual_out
    ERROR_VARIABLE actual_err
    RESULT_VARIABLE actual_code
)

file(READ ${EXPECTED} expected)

set(expected_out "${expected}")
set(footer "")

string(SUBSTRING "${expected}" 0 1 first_character)
string(FIND "${expected}" "\n@" marker)

if(first_character STREQUAL "@")
    set(expected_out "")
    set(footer "${expected}")
elseif(NOT marker EQUAL -1)
    math(EXPR body_length "${marker} + 1")
    string(SUBSTRING "${expected}" 0 ${body_length} expected_out)
    string(SUBSTRING "${expected}" ${body_length} -1 footer)
endif()

set(expected_code 0)
if(footer MATCHES "@exit ([0-9]+)")
    set(expected_code ${CMAKE_MATCH_1})
endif()

if(NOT actual_out STREQUAL expected_out)
    message(FATAL_ERROR "stdout differs\n--- expected\n${expected_out}\n--- actual\n${actual_out}\n--- stderr\n${actual_err}")
endif()

if(NOT actual_code STREQUAL expected_code)
    message(FATAL_ERROR "exit code ${actual_code}, expected ${expected_code}\n${actual_err}")
endif()

string(REGEX MATCHALL "(^|\n)@stderr [^\n]*" needles "${footer}")
foreach(entry IN LISTS needles)
    string(REGEX REPLACE "^\n?@stderr " "" needle "${entry}")
    string(FIND "${actual_err}" "${needle}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "stderr lacks `${needle}`\n--- stderr\n${actual_err}")
    endif()
endforeach()
