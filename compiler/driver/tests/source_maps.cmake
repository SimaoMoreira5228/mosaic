cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC CC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "source_maps.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")

set(source "${WORK_DIR}/src/main.mos")
file(WRITE "${source}" "module main;\n\nfn helper(x: i32) -> i32 {\n    return x + 1;\n}\n\nfn main() {\n    let value = helper(41);\n    print(value);\n}\n")

function(expect_text haystack needle label)
    string(FIND "${haystack}" "${needle}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "${label} is missing `${needle}`")
    endif()
endfunction()

execute_process(
    COMMAND ${CMAKE_COMMAND} -E env "MOSAIC_CACHE=${WORK_DIR}/emit_cache"
        "${MOSAIC}" emit-c "${source}" -o "${WORK_DIR}/whole.c"
    OUTPUT_VARIABLE whole_out
    ERROR_VARIABLE whole_err
    RESULT_VARIABLE whole_code
)
if(NOT whole_code EQUAL 0)
    message(FATAL_ERROR "emit-c failed (${whole_code}): ${whole_err}${whole_out}")
endif()

file(READ "${WORK_DIR}/whole.c" whole_c)
expect_text("${whole_c}" "#line 8 \"${source}\"" "whole-program line directive")
expect_text("${whole_c}" "#line 9 \"${source}\"" "whole-program print directive")

execute_process(
    COMMAND "${CC}" -std=c11 -O0 -o "${WORK_DIR}/whole" "${WORK_DIR}/whole.c"
    OUTPUT_VARIABLE whole_cc_out
    ERROR_VARIABLE whole_cc_err
    RESULT_VARIABLE whole_cc_code
)
if(NOT whole_cc_code EQUAL 0)
    message(FATAL_ERROR "whole.c failed to compile (${whole_cc_code}): ${whole_cc_err}${whole_cc_out}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/whole"
    OUTPUT_VARIABLE whole_run_out
    RESULT_VARIABLE whole_run_code
)
if(NOT whole_run_code EQUAL 0 OR NOT whole_run_out STREQUAL "42\n")
    message(FATAL_ERROR "whole.c printed '${whole_run_out}' (${whole_run_code})")
endif()

execute_process(
    COMMAND ${CMAKE_COMMAND} -E env "MOSAIC_CACHE=${WORK_DIR}/split_cache"
        "${MOSAIC}" emit-c --split "${WORK_DIR}/split" "${source}"
    OUTPUT_VARIABLE split_out
    ERROR_VARIABLE split_err
    RESULT_VARIABLE split_code
)
if(NOT split_code EQUAL 0)
    message(FATAL_ERROR "emit-c --split failed (${split_code}): ${split_err}${split_out}")
endif()

file(GLOB split_modules "${WORK_DIR}/split/module_*.c")
list(LENGTH split_modules split_module_count)
if(split_module_count EQUAL 0)
    message(FATAL_ERROR "emit-c --split wrote no module files")
endif()

set(split_text "")
foreach(module IN LISTS split_modules)
    file(READ "${module}" module_text)
    string(APPEND split_text "${module_text}")
endforeach()

expect_text("${split_text}" "#line 4 \"${source}\"" "split helper directive")
expect_text("${split_text}" "#line 8 \"${source}\"" "split main directive")

set(same_line "${WORK_DIR}/src/same_line.mos")
file(WRITE "${same_line}" "module main;\nfn helper(x: i32) -> i32 { return x + 1; } fn main() { print(helper(2)); }\n")

execute_process(
    COMMAND ${CMAKE_COMMAND} -E env "MOSAIC_CACHE=${WORK_DIR}/same_line_cache"
        "${MOSAIC}" emit-c --split "${WORK_DIR}/split_same_line" "${same_line}"
    OUTPUT_VARIABLE same_line_out
    ERROR_VARIABLE same_line_err
    RESULT_VARIABLE same_line_code
)
if(NOT same_line_code EQUAL 0)
    message(FATAL_ERROR "same-line emit-c --split failed (${same_line_code}): ${same_line_err}${same_line_out}")
endif()

file(GLOB same_line_modules "${WORK_DIR}/split_same_line/module_*.c")
set(same_line_text "")
foreach(module IN LISTS same_line_modules)
    file(READ "${module}" module_text)
    string(APPEND same_line_text "${module_text}")
endforeach()

string(REGEX MATCHALL "#line 2 " same_line_directives "${same_line_text}")
list(LENGTH same_line_directives same_line_count)
if(same_line_count LESS 2)
    message(FATAL_ERROR "each function unit did not reset its first #line: ${same_line_text}")
endif()

set(wrapper "${WORK_DIR}/cc-recorder.sh")
set(record "${WORK_DIR}/cc-invocations.txt")
file(WRITE "${wrapper}" "#!/bin/sh\nprintf '%s\\n' \"$*\" >> \"$MOSAIC_CC_RECORD\"\nexec \"$MOSAIC_REAL_CC\" \"$@\"\n")
file(CHMOD "${wrapper}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
file(WRITE "${record}" "")

function(build_recorded name extra_flags)
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E env
            "MOSAIC_CACHE=${WORK_DIR}/build_cache"
            "MOSAIC_CC_RECORD=${record}"
            "MOSAIC_REAL_CC=${CC}"
            "CC=${wrapper}"
            "${MOSAIC}" build ${extra_flags} "${source}" -o "${WORK_DIR}/${name}"
        OUTPUT_VARIABLE build_out
        ERROR_VARIABLE build_err
        RESULT_VARIABLE build_code
    )
    if(NOT build_code EQUAL 0)
        message(FATAL_ERROR "build ${name} failed (${build_code}): ${build_err}${build_out}")
    endif()
endfunction()

build_recorded(debug --debug)
file(READ "${record}" debug_record)
if(NOT debug_record MATCHES "(^|[ \n])-O0([ \n]|$)")
    message(FATAL_ERROR "debug build did not pass -O0: ${debug_record}")
endif()
if(NOT debug_record MATCHES "(^|[ \n])-g([ \n]|$)")
    message(FATAL_ERROR "debug build did not pass -g: ${debug_record}")
endif()
if(debug_record MATCHES "(^|[ \n])-O2([ \n]|$)")
    message(FATAL_ERROR "debug build passed -O2: ${debug_record}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/debug"
    OUTPUT_VARIABLE debug_run_out
    RESULT_VARIABLE debug_run_code
)
if(NOT debug_run_code EQUAL 0 OR NOT debug_run_out STREQUAL "42\n")
    message(FATAL_ERROR "debug program printed '${debug_run_out}' (${debug_run_code})")
endif()

file(WRITE "${record}" "")
build_recorded(optimized "")
file(READ "${record}" optimized_record)
if(NOT optimized_record MATCHES "(^|[ \n])-O2([ \n]|$)")
    message(FATAL_ERROR "optimized build reused the debug objects: ${optimized_record}")
endif()
if(optimized_record MATCHES "(^|[ \n])-g([ \n]|$)")
    message(FATAL_ERROR "optimized build passed -g: ${optimized_record}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/optimized"
    OUTPUT_VARIABLE optimized_run_out
    RESULT_VARIABLE optimized_run_code
)
if(NOT optimized_run_code EQUAL 0 OR NOT optimized_run_out STREQUAL "42\n")
    message(FATAL_ERROR "optimized program printed '${optimized_run_out}' (${optimized_run_code})")
endif()

execute_process(
    COMMAND ${CMAKE_COMMAND} -E env "MOSAIC_CACHE=${WORK_DIR}/run_cache"
        "${MOSAIC}" run --debug "${source}"
    OUTPUT_VARIABLE run_out
    ERROR_VARIABLE run_err
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0)
    message(FATAL_ERROR "run --debug failed (${run_code}): ${run_err}")
endif()
if(NOT run_out STREQUAL "42\n")
    message(FATAL_ERROR "run --debug printed '${run_out}'")
endif()

execute_process(
    COMMAND ${CMAKE_COMMAND} -E env "MOSAIC_CACHE=${WORK_DIR}/run_via_c_cache"
        "${MOSAIC}" run --via-c --debug "${source}"
    OUTPUT_VARIABLE run_via_c_out
    ERROR_VARIABLE run_via_c_err
    RESULT_VARIABLE run_via_c_code
)
if(NOT run_via_c_code EQUAL 0)
    message(FATAL_ERROR "run --via-c --debug failed (${run_via_c_code}): ${run_via_c_err}")
endif()
if(NOT run_via_c_out STREQUAL "42\n")
    message(FATAL_ERROR "run --via-c --debug printed '${run_via_c_out}'")
endif()
