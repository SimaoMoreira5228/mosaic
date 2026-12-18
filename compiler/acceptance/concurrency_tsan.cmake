foreach(required MOSAIC COMPILERS PROGRAM EXPECTED WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "concurrency_tsan.cmake needs -D${required}=...")
    endif()
endforeach()

file(MAKE_DIRECTORY "${WORK_DIR}")

execute_process(
    COMMAND "${MOSAIC}" emit-c "${PROGRAM}" -o "${WORK_DIR}/program.c"
    RESULT_VARIABLE emit_code
    ERROR_VARIABLE emit_error
)
if(NOT emit_code EQUAL 0)
    message(FATAL_ERROR "emit-c failed for ${PROGRAM} (${emit_code})\n${emit_error}")
endif()

string(REPLACE ";" "|" compiler_regex "${COMPILERS}")
string(REPLACE "," ";" COMPILERS "${COMPILERS}")
set(attempted FALSE)
set(ran FALSE)
foreach(compiler IN LISTS COMPILERS)
    find_program(compiler_path "${compiler}")
    if(NOT compiler_path)
        unset(compiler_path CACHE)
        continue()
    endif()
    unset(compiler_path CACHE)
    set(attempted TRUE)

    execute_process(
        COMMAND "${compiler}" -g -fsanitize=thread -pthread
            "${WORK_DIR}/program.c" -o "${WORK_DIR}/program" -lm
        RESULT_VARIABLE compile_code
        ERROR_VARIABLE compile_error
    )
    if(NOT compile_code EQUAL 0)
        continue()
    endif()

    execute_process(
        COMMAND "${WORK_DIR}/program"
        OUTPUT_VARIABLE actual_out
        ERROR_VARIABLE actual_err
        RESULT_VARIABLE run_code
    )
    if(NOT run_code EQUAL 0 AND actual_err MATCHES "unexpected memory mapping|failed to intercept")
        continue()
    endif()

    file(READ "${EXPECTED}" expected)
    set(expected_out "${expected}")
    set(footer "")
    string(FIND "${expected}" "\n@" marker)
    if(NOT marker EQUAL -1)
        math(EXPR body_length "${marker} + 1")
        string(SUBSTRING "${expected}" 0 ${body_length} expected_out)
        string(SUBSTRING "${expected}" ${body_length} -1 footer)
    endif()

    set(expected_code 0)
    if(footer MATCHES "@exit ([0-9]+)")
        set(expected_code ${CMAKE_MATCH_1})
    endif()

    if(NOT run_code EQUAL expected_code)
        message(FATAL_ERROR "${compiler} TSan run failed with ${run_code}, expected ${expected_code}\n${actual_err}")
    endif()
    if(NOT actual_out STREQUAL expected_out)
        message(FATAL_ERROR "${compiler} TSan stdout differs\n--- expected\n${expected_out}\n--- actual\n${actual_out}\n--- stderr\n${actual_err}")
    endif()

    string(REGEX MATCHALL "(^|\n)@stderr [^\n]*" needles "${footer}")
    foreach(entry IN LISTS needles)
        string(REGEX REPLACE "^\n?@stderr " "" needle "${entry}")
        string(FIND "${actual_err}" "${needle}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "${compiler} TSan stderr lacks `${needle}`\n--- stderr\n${actual_err}")
        endif()
    endforeach()
    set(ran TRUE)
    break()
endforeach()

if(NOT ran)
    if(attempted)
        message(STATUS "ThreadSanitizer is unavailable for ${PROGRAM}")
    else()
        message(STATUS "no TSan-capable C compiler found")
    endif()
endif()
