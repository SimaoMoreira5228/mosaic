cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC CC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "attributes.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/program.mos" [=[
module main;

@noinline
fn cold(value: i32) -> i32 {
    return value + 1;
}

@used
fn kept() -> i32 {
    return 41;
}

@noinline
@export("c_cold")
pub fn exported_cold(value: i32) -> i32 {
    return cold(value);
}

fn main() {
    print(cold(41));
}
]=])

set(expected_out "42\n")

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env MOSAIC_CACHE=off
        "${MOSAIC}" run --via-c --cc "${CC}"
        --cflag -Wall --cflag -Wextra --cflag -Werror --cflag -pedantic program.mos
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE run_out
    ERROR_VARIABLE run_err
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0)
    message(FATAL_ERROR "generated C run failed: ${run_err}")
endif()
if(NOT run_out STREQUAL expected_out)
    message(FATAL_ERROR "generated C output differs: ${run_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" emit-c -o "${WORK_DIR}/whole.c" program.mos
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE emit_out
    ERROR_VARIABLE emit_err
    RESULT_VARIABLE emit_code
)
if(NOT emit_code EQUAL 0)
    message(FATAL_ERROR "emit-c failed: ${emit_err}${emit_out}")
endif()

file(READ "${WORK_DIR}/whole.c" c_text)
foreach(needle
    "#define MO_NOINLINE"
    "#define MO_USED"
    "MO_NOINLINE static int32_t _M"
    "MO_USED static int32_t _M"
    "MO_NOINLINE int32_t c_cold(int32_t a1)"
)
    string(FIND "${c_text}" "${needle}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "generated C is missing '${needle}'")
    endif()
endforeach()
foreach(needle "#pragma GCC" "__atomic_")
    string(FIND "${c_text}" "${needle}" found)
    if(NOT found EQUAL -1)
        message(FATAL_ERROR "portable generated C contains '${needle}'")
    endif()
endforeach()

execute_process(
    COMMAND "${CC}" -std=c11 -O2 -Wall -Wextra -Werror -pedantic
        -o "${WORK_DIR}/whole" "${WORK_DIR}/whole.c"
    OUTPUT_VARIABLE cc_out
    ERROR_VARIABLE cc_err
    RESULT_VARIABLE cc_code
)
if(NOT cc_code EQUAL 0)
    message(FATAL_ERROR "strict C compilation failed: ${cc_err}${cc_out}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/whole"
    OUTPUT_VARIABLE whole_out
    ERROR_VARIABLE whole_err
    RESULT_VARIABLE whole_code
)
if(NOT whole_code EQUAL 0)
    message(FATAL_ERROR "compiled program failed: ${whole_err}")
endif()
if(NOT whole_out STREQUAL expected_out)
    message(FATAL_ERROR "compiled program output differs: ${whole_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" emit-c --c-profile extensions
        -o "${WORK_DIR}/extensions.c" program.mos
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE ext_emit_out
    ERROR_VARIABLE ext_emit_err
    RESULT_VARIABLE ext_emit_code
)
if(NOT ext_emit_code EQUAL 0)
    message(FATAL_ERROR "emit-c --c-profile extensions failed: ${ext_emit_err}${ext_emit_out}")
endif()

file(READ "${WORK_DIR}/extensions.c" ext_text)
foreach(needle
    "#define MO_NOINLINE __attribute__((noinline))"
    "#define MO_USED __attribute__((used))"
    "#define MO_NORETURN _Noreturn"
)
    string(FIND "${ext_text}" "${needle}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "extensions C is missing '${needle}'")
    endif()
endforeach()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env MOSAIC_CACHE=off
        "MOSAIC_CC=${CC}" "CC=/nonexistent/mosaic-cc"
        "${MOSAIC}" run --via-c
        --cflag -Wall --cflag -Wextra --cflag -Werror --cflag -pedantic program.mos
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE env_out
    ERROR_VARIABLE env_err
    RESULT_VARIABLE env_code
)
if(NOT env_code EQUAL 0)
    message(FATAL_ERROR "MOSAIC_CC run failed: ${env_err}")
endif()
if(NOT env_out STREQUAL expected_out)
    message(FATAL_ERROR "MOSAIC_CC output differs: ${env_out}")
endif()
