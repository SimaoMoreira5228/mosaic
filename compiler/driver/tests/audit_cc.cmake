cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "audit_cc.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/main.c" [=[
#include <stdio.h>
int helper(void);
int main(void) {
    printf("%s %d\n", "cc ok", helper());
    return 0;
}
]=])

file(WRITE "${WORK_DIR}/helper.c" [=[
int helper(void) {
    return 7;
}
]=])

file(WRITE "${WORK_DIR}/bad.c" [=[
int broken( {
    return 0;
}
]=])

file(WRITE "${WORK_DIR}/unresolved.c" [=[
void missing_symbol(void);
int main(void) {
    missing_symbol();
    return 0;
}
]=])

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env
        "TMPDIR=${WORK_DIR}"
        "PATH=/nonexistent"
        "MOSAIC_CACHE=off"
        "${MOSAIC}" cc -O2 -o "${WORK_DIR}/program" "${WORK_DIR}/main.c" "${WORK_DIR}/helper.c"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE cc_out
    ERROR_VARIABLE cc_err
    RESULT_VARIABLE cc_code
)
if(NOT cc_code EQUAL 0)
    message(FATAL_ERROR "mosaic cc failed:\n${cc_out}${cc_err}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/program"
    OUTPUT_VARIABLE run_out
    ERROR_VARIABLE run_err
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0 OR NOT run_out STREQUAL "cc ok 7\n")
    message(FATAL_ERROR "program failed (${run_code}): ${run_out}${run_err}")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env
        "TMPDIR=${WORK_DIR}"
        "PATH=/nonexistent"
        "MOSAIC_CACHE=off"
        "${MOSAIC}" cc -c -o "${WORK_DIR}/bad.o" "${WORK_DIR}/bad.c"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE bad_out
    ERROR_VARIABLE bad_err
    RESULT_VARIABLE bad_code
)
if(bad_code EQUAL 0 OR NOT bad_err MATCHES "error:")
    message(FATAL_ERROR "bad C diagnostics were not reported:\n${bad_out}${bad_err}")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env
        "TMPDIR=${WORK_DIR}"
        "PATH=/nonexistent"
        "MOSAIC_CACHE=off"
        "${MOSAIC}" cc -o "${WORK_DIR}/unresolved" "${WORK_DIR}/unresolved.c"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE link_out
    ERROR_VARIABLE link_err
    RESULT_VARIABLE link_code
)
if(link_code EQUAL 0 OR NOT link_err MATCHES "missing_symbol|undefined")
    message(FATAL_ERROR "link diagnostics were not reported:\n${link_out}${link_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" --version
    OUTPUT_VARIABLE version_out
    RESULT_VARIABLE version_code
)
if(NOT version_code EQUAL 0 OR NOT version_out MATCHES "embedded llvm/clang 22\\.1\\.8")
    message(FATAL_ERROR "unexpected mosaic --version output:\n${version_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" audit --format=json "${WORK_DIR}/program"
    OUTPUT_VARIABLE audit_out
    ERROR_VARIABLE audit_err
    RESULT_VARIABLE audit_code
)
if(NOT audit_code EQUAL 0)
    message(FATAL_ERROR "mosaic audit failed:\n${audit_err}")
endif()
if(NOT audit_out MATCHES "\"format\": \"elf" OR NOT audit_out MATCHES "\"arch\": \"x86_64\"")
    message(FATAL_ERROR "unexpected audit output:\n${audit_out}")
endif()

if(DEFINED SYSROOT_ROOT AND EXISTS "${SYSROOT_ROOT}/x86_64-linux-musl/include/stdio.h")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env
            "MOSAIC_SYSROOT_ROOT=${SYSROOT_ROOT}"
            "${MOSAIC}" doctor --target x86_64-linux-musl --format=json
        OUTPUT_VARIABLE doctor_out
        ERROR_VARIABLE doctor_err
        RESULT_VARIABLE doctor_code
    )
    if(NOT doctor_code EQUAL 0)
        message(FATAL_ERROR "mosaic doctor failed:\n${doctor_out}${doctor_err}")
    endif()
    if(NOT doctor_out MATCHES "\"ok\": true")
        message(FATAL_ERROR "unexpected doctor output:\n${doctor_out}")
    endif()
endif()
