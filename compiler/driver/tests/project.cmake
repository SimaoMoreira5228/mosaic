file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")
file(MAKE_DIRECTORY "${WORK_DIR}/vendor/util/src")

file(WRITE "${WORK_DIR}/mosaic.toml" [=[
[package]
name = "demo"
version = "0.1.0"

[dependencies]
util = { path = "vendor/util" }
]=])

file(WRITE "${WORK_DIR}/src/main.mos" [=[
module main;

import util;

fn main() {
    print(util.answer());
}
]=])

file(WRITE "${WORK_DIR}/vendor/util/mosaic.toml" [=[
[package]
name = "util"
sources = ["src"]
]=])

file(WRITE "${WORK_DIR}/vendor/util/src/lib.mos" [=[
module util;

pub fn answer() -> i32 {
    return 42;
}
]=])

execute_process(
    COMMAND "${MOSAIC}" run
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE run_out
    ERROR_VARIABLE run_err
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0)
    message(FATAL_ERROR "project run failed: ${run_err}")
endif()
if(NOT run_out STREQUAL "42\n")
    message(FATAL_ERROR "project run printed '${run_out}', expected '42\\n'")
endif()

execute_process(
    COMMAND "${MOSAIC}" check
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE check_out
    ERROR_VARIABLE check_err
    RESULT_VARIABLE check_code
)
if(NOT check_code EQUAL 0)
    message(FATAL_ERROR "project check failed: ${check_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" build
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE build_out
    ERROR_VARIABLE build_err
    RESULT_VARIABLE build_code
)
if(NOT build_code EQUAL 0)
    message(FATAL_ERROR "project build failed: ${build_err}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/build/demo"
    OUTPUT_VARIABLE built_out
    ERROR_VARIABLE built_err
    RESULT_VARIABLE built_code
)
if(NOT built_code EQUAL 0)
    message(FATAL_ERROR "built binary failed: ${built_err}")
endif()
if(NOT built_out STREQUAL "42\n")
    message(FATAL_ERROR "built binary printed '${built_out}', expected '42\\n'")
endif()

file(WRITE "${WORK_DIR}/mosaic.toml" [=[
[package]
name = "demo"

[dependencies]
util = { git = "https://example.org/util.git", rev = "abc" }
]=])

execute_process(
    COMMAND "${MOSAIC}" check
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE bad_out
    ERROR_VARIABLE bad_err
    RESULT_VARIABLE bad_code
)
if(bad_code EQUAL 0)
    message(FATAL_ERROR "git dependency should fail until the git resolver exists")
endif()
