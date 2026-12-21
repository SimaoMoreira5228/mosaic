cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "c_dependency_config.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/dep/src")
file(MAKE_DIRECTORY "${WORK_DIR}/root/src")

file(WRITE "${WORK_DIR}/dep/mosaic.toml" [=[
[package]
name = "cdep"

[c.native]
headers = ["native.h"]
sources = ["native.c"]
include_dirs = ["."]
defines = ["NATIVE_BASE=40"]
cflags = ["-DNATIVE_EXTRA=2"]
]=])
file(WRITE "${WORK_DIR}/dep/native.h" "int native_value(void);\n")
file(WRITE "${WORK_DIR}/dep/native.c" "#include \"native.h\"\nint native_value(void) { return NATIVE_BASE + NATIVE_EXTRA; }\n")
file(WRITE "${WORK_DIR}/dep/src/lib.mos" [=[
module cdep;

import c "native.h" as native;

pub fn answer() -> c_int {
    return unsafe { native.native_value() };
}
]=])

file(WRITE "${WORK_DIR}/root/mosaic.toml" [=[
[package]
name = "root"

[dependencies]
cdep = { path = "../dep" }
]=])
file(WRITE "${WORK_DIR}/root/src/main.mos" [=[
module main;

import cdep;

fn main() { print(cdep.answer()); }
]=])

execute_process(
    COMMAND "${MOSAIC}" build -o "${WORK_DIR}/demo"
    WORKING_DIRECTORY "${WORK_DIR}/root"
    OUTPUT_VARIABLE build_out
    ERROR_VARIABLE build_err
    RESULT_VARIABLE build_code
)
if(NOT build_code EQUAL 0)
    message(FATAL_ERROR "dependency C config build failed (${build_code}): ${build_err}${build_out}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/demo"
    OUTPUT_VARIABLE run_out
    ERROR_VARIABLE run_err
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0 OR NOT run_out STREQUAL "42\n")
    message(FATAL_ERROR "dependency C config printed '${run_out}': ${run_err}")
endif()
