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

find_program(GIT_EXECUTABLE git)
if(NOT GIT_EXECUTABLE)
    message(STATUS "git not found; skipping the git dependency project test")
    return()
endif()

file(MAKE_DIRECTORY "${WORK_DIR}/repo/libs/util/src")
file(WRITE "${WORK_DIR}/repo/libs/util/mosaic.toml" [=[
[package]
name = "util"
]=])
file(WRITE "${WORK_DIR}/repo/libs/util/src/lib.mos" [=[
module util;

pub fn answer() -> i32 {
    return 42;
}
]=])

execute_process(
    COMMAND "${GIT_EXECUTABLE}" init --quiet "${WORK_DIR}/repo"
    RESULT_VARIABLE git_code
)
if(NOT git_code EQUAL 0)
    message(FATAL_ERROR "git init failed")
endif()

execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${WORK_DIR}/repo" add -A
    RESULT_VARIABLE git_code
)
if(NOT git_code EQUAL 0)
    message(FATAL_ERROR "git add failed")
endif()

execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${WORK_DIR}/repo"
        -c "user.name=mosaic" -c "user.email=mosaic@example.com" commit -qm init
    RESULT_VARIABLE git_code
)
if(NOT git_code EQUAL 0)
    message(FATAL_ERROR "git commit failed")
endif()

execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${WORK_DIR}/repo" rev-parse HEAD
    OUTPUT_VARIABLE commit
    RESULT_VARIABLE git_code
)
if(NOT git_code EQUAL 0)
    message(FATAL_ERROR "git rev-parse failed")
endif()
string(STRIP "${commit}" commit)

file(WRITE "${WORK_DIR}/mosaic.toml" [=[
[package]
name = "demo"

[dependencies]
util = { git = "REPO", rev = "COMMIT", dir = "libs/util" }
]=])
file(READ "${WORK_DIR}/mosaic.toml" manifest)
string(REPLACE "REPO" "${WORK_DIR}/repo" manifest "${manifest}")
string(REPLACE "COMMIT" "${commit}" manifest "${manifest}")
file(WRITE "${WORK_DIR}/mosaic.toml" "${manifest}")

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE_DIR=${WORK_DIR}/cache"
        "${MOSAIC}" run
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE git_run_out
    ERROR_VARIABLE git_run_err
    RESULT_VARIABLE git_run_code
)
if(NOT git_run_code EQUAL 0)
    message(FATAL_ERROR "git dependency run failed: ${git_run_err}")
endif()
if(NOT git_run_out STREQUAL "42\n")
    message(FATAL_ERROR "git dependency printed '${git_run_out}', expected '42\\n'")
endif()

file(READ "${WORK_DIR}/mosaic.lock" lock)
if(NOT lock MATCHES "commit = \"${commit}\"")
    message(FATAL_ERROR "lockfile does not pin the commit")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE_DIR=${WORK_DIR}/cache"
        "${MOSAIC}" check
    WORKING_DIRECTORY "${WORK_DIR}"
    ERROR_VARIABLE git_check_err
    RESULT_VARIABLE git_check_code
)
if(NOT git_check_code EQUAL 0)
    message(FATAL_ERROR "cached git dependency failed: ${git_check_err}")
endif()
