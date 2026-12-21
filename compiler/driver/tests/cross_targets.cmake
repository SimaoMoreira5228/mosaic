cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR SYSROOT_ROOT)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "cross_targets.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/main.mos" [=[
module main;

fn main() {
    print("cross ok");
}
]=])

file(WRITE "${WORK_DIR}/main.c" [=[
#include <stdio.h>
int main(void) {
    printf("cc cross ok\n");
    return 0;
}
]=])

function(expect_audit path pattern)
    execute_process(
        COMMAND "${MOSAIC}" audit --format=json "${path}"
        OUTPUT_VARIABLE audit_out
        ERROR_VARIABLE audit_err
        RESULT_VARIABLE audit_code
    )
    if(NOT audit_code EQUAL 0)
        message(FATAL_ERROR "audit failed for ${path}:\n${audit_err}")
    endif()
    if(NOT audit_out MATCHES "${pattern}")
        message(FATAL_ERROR "audit for ${path} missed ${pattern}:\n${audit_out}")
    endif()
endfunction()

if(EXISTS "${SYSROOT_ROOT}/x86_64-linux-musl/include/stdio.h")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env
            "MOSAIC_SYSROOT_ROOT=${SYSROOT_ROOT}"
            "MOSAIC_CACHE=off"
            "${MOSAIC}" build "${WORK_DIR}/main.mos"
            --target x86_64-linux-musl -o "${WORK_DIR}/musl-program"
        OUTPUT_VARIABLE musl_out
        ERROR_VARIABLE musl_err
        RESULT_VARIABLE musl_code
    )
    if(NOT musl_code EQUAL 0)
        message(FATAL_ERROR "musl build failed:\n${musl_out}${musl_err}")
    endif()

    execute_process(
        COMMAND "${WORK_DIR}/musl-program"
        OUTPUT_VARIABLE musl_run
        RESULT_VARIABLE musl_run_code
    )
    if(NOT musl_run_code EQUAL 0 OR NOT musl_run STREQUAL "cross ok\n")
        message(FATAL_ERROR "musl program failed: ${musl_run}")
    endif()
    expect_audit("${WORK_DIR}/musl-program" "\"format\": \"elf-exec\"")
    expect_audit("${WORK_DIR}/musl-program" "\"needed\": \\[\\]")

    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env
            "MOSAIC_SYSROOT_ROOT=${SYSROOT_ROOT}"
            "MOSAIC_CACHE=off"
            "${MOSAIC}" cc --target=x86_64-linux-musl
            -o "${WORK_DIR}/musl-cc" "${WORK_DIR}/main.c"
        OUTPUT_VARIABLE musl_cc_out
        ERROR_VARIABLE musl_cc_err
        RESULT_VARIABLE musl_cc_code
    )
    if(NOT musl_cc_code EQUAL 0)
        message(FATAL_ERROR "musl cc failed:\n${musl_cc_out}${musl_cc_err}")
    endif()
    expect_audit("${WORK_DIR}/musl-cc" "\"format\": \"elf-exec\"")
endif()

if(EXISTS "${SYSROOT_ROOT}/x86_64-windows-gnu/include/stdio.h")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env
            "MOSAIC_SYSROOT_ROOT=${SYSROOT_ROOT}"
            "MOSAIC_CACHE=off"
            "${MOSAIC}" build "${WORK_DIR}/main.mos"
            --target x86_64-windows-gnu -o "${WORK_DIR}/windows-program.exe"
        OUTPUT_VARIABLE win_out
        ERROR_VARIABLE win_err
        RESULT_VARIABLE win_code
    )
    if(NOT win_code EQUAL 0)
        message(FATAL_ERROR "windows build failed:\n${win_out}${win_err}")
    endif()
    expect_audit("${WORK_DIR}/windows-program.exe" "\"format\": \"pe\"")
    expect_audit("${WORK_DIR}/windows-program.exe" "\"subsystem\": \"console\"")

    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env
            "MOSAIC_SYSROOT_ROOT=${SYSROOT_ROOT}"
            "MOSAIC_CACHE=off"
            "${MOSAIC}" cc --target=x86_64-windows-gnu
            -o "${WORK_DIR}/windows-cc.exe" "${WORK_DIR}/main.c"
        OUTPUT_VARIABLE win_cc_out
        ERROR_VARIABLE win_cc_err
        RESULT_VARIABLE win_cc_code
    )
    if(NOT win_cc_code EQUAL 0)
        message(FATAL_ERROR "windows cc failed:\n${win_cc_out}${win_cc_err}")
    endif()
    expect_audit("${WORK_DIR}/windows-cc.exe" "\"format\": \"pe\"")
endif()
if(EXISTS "${SYSROOT_ROOT}/x86_64-linux-gnu.2.17/include/stdio.h")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env
            "MOSAIC_SYSROOT_ROOT=${SYSROOT_ROOT}"
            "MOSAIC_CACHE=off"
            "${MOSAIC}" build "${WORK_DIR}/main.mos"
            --target x86_64-linux-gnu.2.17 -o "${WORK_DIR}/glibc-program"
        OUTPUT_VARIABLE glibc_out
        ERROR_VARIABLE glibc_err
        RESULT_VARIABLE glibc_code
    )
    if(NOT glibc_code EQUAL 0)
        message(FATAL_ERROR "glibc build failed:\n${glibc_out}${glibc_err}")
    endif()

    execute_process(
        COMMAND "${WORK_DIR}/glibc-program"
        OUTPUT_VARIABLE glibc_run
        RESULT_VARIABLE glibc_run_code
    )
    if(NOT glibc_run_code EQUAL 0 OR NOT glibc_run STREQUAL "cross ok\n")
        message(FATAL_ERROR "glibc program failed: ${glibc_run}")
    endif()
    expect_audit("${WORK_DIR}/glibc-program" "\"format\": \"elf-dyn\"")
    expect_audit("${WORK_DIR}/glibc-program" "GLIBC_2\\.2\\.5")
    expect_audit("${WORK_DIR}/glibc-program" "\"arch\": \"x86_64\"")
endif()
if(EXISTS "${SYSROOT_ROOT}/aarch64-darwin.13.0/usr/lib/libSystem.tbd")
    foreach(darwin_target IN ITEMS aarch64-apple-darwin.13.0 x86_64-apple-darwin.13.0)
        string(REPLACE "." "_" darwin_name "${darwin_target}")
        set(darwin_output "${WORK_DIR}/${darwin_name}")
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env
                "MOSAIC_SYSROOT_ROOT=${SYSROOT_ROOT}"
                "MOSAIC_CACHE=off"
                "${MOSAIC}" build "${WORK_DIR}/main.mos"
                --target "${darwin_target}" -o "${darwin_output}"
            OUTPUT_VARIABLE darwin_out
            ERROR_VARIABLE darwin_err
            RESULT_VARIABLE darwin_code
        )
        if(NOT darwin_code EQUAL 0)
            message(FATAL_ERROR "darwin build failed for ${darwin_target}:\n${darwin_out}${darwin_err}")
        endif()
        expect_audit("${darwin_output}" "\"format\": \"macho\"")
        expect_audit("${darwin_output}" "\"min_os\": \"13\\.0\\.0\"")
    endforeach()
endif()
if(EXISTS "${SYSROOT_ROOT}/aarch64-linux-gnu.2.17/include/stdio.h")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env
            "MOSAIC_SYSROOT_ROOT=${SYSROOT_ROOT}"
            "MOSAIC_CACHE=off"
            "${MOSAIC}" build "${WORK_DIR}/main.mos"
            --target aarch64-linux-gnu.2.17 -o "${WORK_DIR}/glibc-aarch64"
        OUTPUT_VARIABLE glibc_arm_out
        ERROR_VARIABLE glibc_arm_err
        RESULT_VARIABLE glibc_arm_code
    )
    if(NOT glibc_arm_code EQUAL 0)
        message(FATAL_ERROR "aarch64 glibc build failed:\n${glibc_arm_out}${glibc_arm_err}")
    endif()
    expect_audit("${WORK_DIR}/glibc-aarch64" "\"arch\": \"aarch64\"")
    expect_audit("${WORK_DIR}/glibc-aarch64" "GLIBC_2\\.17")
endif()
if(EXISTS "${SYSROOT_ROOT}/riscv64-linux-gnu.2.27/include/stdio.h")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env
            "MOSAIC_SYSROOT_ROOT=${SYSROOT_ROOT}"
            "MOSAIC_CACHE=off"
            "${MOSAIC}" build "${WORK_DIR}/main.mos"
            --target riscv64-linux-gnu.2.27 -o "${WORK_DIR}/glibc-riscv64"
        OUTPUT_VARIABLE glibc_rv_out
        ERROR_VARIABLE glibc_rv_err
        RESULT_VARIABLE glibc_rv_code
    )
    if(NOT glibc_rv_code EQUAL 0)
        message(FATAL_ERROR "riscv64 glibc build failed:\n${glibc_rv_out}${glibc_rv_err}")
    endif()
    expect_audit("${WORK_DIR}/glibc-riscv64" "\"arch\": \"riscv\"")
    expect_audit("${WORK_DIR}/glibc-riscv64" "GLIBC_2\\.27")
endif()
function(check_glibc_target target expected_arch expected_version)
    string(REPLACE "." "_" name "${target}")
    if(NOT EXISTS "${SYSROOT_ROOT}/${target}/include/stdio.h")
        return()
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env
            "MOSAIC_SYSROOT_ROOT=${SYSROOT_ROOT}"
            "MOSAIC_CACHE=off"
            "${MOSAIC}" build "${WORK_DIR}/main.mos"
            --target "${target}" -o "${WORK_DIR}/glibc-${name}"
        OUTPUT_VARIABLE glibc_out
        ERROR_VARIABLE glibc_err
        RESULT_VARIABLE glibc_code
    )
    if(NOT glibc_code EQUAL 0)
        message(FATAL_ERROR "${target} glibc build failed:\n${glibc_out}${glibc_err}")
    endif()
    expect_audit("${WORK_DIR}/glibc-${name}" "\"arch\": \"${expected_arch}\"")
    expect_audit("${WORK_DIR}/glibc-${name}" "${expected_version}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env
            "MOSAIC_SYSROOT_ROOT=${SYSROOT_ROOT}"
            "MOSAIC_CACHE=off"
            "${MOSAIC}" cc --target=${target}
            -o "${WORK_DIR}/glibc-cc-${name}" "${WORK_DIR}/main.c"
        OUTPUT_VARIABLE glibc_cc_out
        ERROR_VARIABLE glibc_cc_err
        RESULT_VARIABLE glibc_cc_code
    )
    if(NOT glibc_cc_code EQUAL 0)
        message(FATAL_ERROR "${target} glibc cc failed:\n${glibc_cc_out}${glibc_cc_err}")
    endif()
    expect_audit("${WORK_DIR}/glibc-cc-${name}" "\"arch\": \"${expected_arch}\"")
endfunction()

check_glibc_target(arm-linux-gnu.2.17 arm "GLIBC_2\\.4")
check_glibc_target(i686-linux-gnu.2.17 x86 "GLIBC_2\\.0")
check_glibc_target(riscv32-linux-gnu.2.35 riscv "GLIBC_2\\.34")
