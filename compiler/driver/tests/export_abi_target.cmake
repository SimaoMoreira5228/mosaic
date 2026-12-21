cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "export_abi_target.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/aggregate.mos" [=[
module aggregate;

@export("pick")
pub fn pick(value: Option<i32>) -> Option<i32> {
    return value;
}
]=])

file(WRITE "${WORK_DIR}/portable.mos" [=[
module portable;

@export("pick_pointer")
pub fn pick_pointer(value: Option<&i32>) -> Option<&i32> {
    return value;
}
]=])

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE=off"
        "${MOSAIC}" check "${WORK_DIR}/aggregate.mos"
    OUTPUT_VARIABLE host_out
    ERROR_VARIABLE host_err
    RESULT_VARIABLE host_code
)
if(NOT host_code EQUAL 0)
    message(FATAL_ERROR "host aggregate export should be accepted: ${host_err}${host_out}")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE=off"
        "${MOSAIC}" check --target x86_64-linux-musl "${WORK_DIR}/aggregate.mos"
    OUTPUT_VARIABLE cross_out
    ERROR_VARIABLE cross_err
    RESULT_VARIABLE cross_code
)
if(cross_code EQUAL 0)
    message(FATAL_ERROR "untested-target aggregate export should be rejected: ${cross_out}")
endif()

set(cross_text "${cross_err}${cross_out}")
if(NOT cross_text MATCHES "E-TYPE-EXPORT")
    message(FATAL_ERROR "missing E-TYPE-EXPORT for aggregate export: ${cross_text}")
endif()
if(NOT cross_text MATCHES "no ABI conformance test")
    message(FATAL_ERROR "missing conformance-test explanation: ${cross_text}")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE=off"
        "${MOSAIC}" check --target x86_64-linux-musl "${WORK_DIR}/portable.mos"
    OUTPUT_VARIABLE portable_out
    ERROR_VARIABLE portable_err
    RESULT_VARIABLE portable_code
)
if(NOT portable_code EQUAL 0)
    message(FATAL_ERROR "pointer Option export should remain portable: ${portable_err}${portable_out}")
endif()
