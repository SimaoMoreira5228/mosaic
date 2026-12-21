cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "embedded_build.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

set(source "${WORK_DIR}/main.mos")
file(WRITE "${source}" [=[
module main;

fn main() {
    print("embedded ok");
}
]=])

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env
        "TMPDIR=${WORK_DIR}"
        "PATH=/nonexistent"
        "MOSAIC_CACHE=off"
        "${MOSAIC}" build "${source}" -o "${WORK_DIR}/program" --timings
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE build_out
    ERROR_VARIABLE build_err
    RESULT_VARIABLE build_code
)
if(NOT build_code EQUAL 0)
    message(FATAL_ERROR "embedded build failed (${build_code}):\n${build_out}${build_err}")
endif()
if(NOT build_err MATCHES "pch:")
    message(FATAL_ERROR "timings did not report the PCH phase:\n${build_err}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/program"
    OUTPUT_VARIABLE run_out
    ERROR_VARIABLE run_err
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0 OR NOT run_out STREQUAL "embedded ok\n")
    message(FATAL_ERROR "program failed (${run_code}): ${run_out}${run_err}")
endif()
