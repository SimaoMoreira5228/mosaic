foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "cache.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

set(cache_dir "${WORK_DIR}/cache")
set(source "${WORK_DIR}/program.mos")

function(write_program text)
    file(WRITE "${source}" "module cache_test;\n\nfn main() -> i32 {\n    print(\"${text}\");\n    return 0;\n}\n")
endfunction()

function(build_and_run name expected)
    set(executable "${WORK_DIR}/${name}")

    execute_process(
        COMMAND ${CMAKE_COMMAND} -E env "MOSAIC_CACHE=${cache_dir}"
            "${MOSAIC}" build "${source}" -o "${executable}"
        OUTPUT_VARIABLE build_out
        ERROR_VARIABLE build_err
        RESULT_VARIABLE build_code
    )
    if(NOT build_code EQUAL 0)
        message(FATAL_ERROR "build '${name}' failed (${build_code}): ${build_err}${build_out}")
    endif()

    execute_process(
        COMMAND "${executable}"
        OUTPUT_VARIABLE run_out
        ERROR_VARIABLE run_err
        RESULT_VARIABLE run_code
    )
    if(NOT run_code EQUAL 0)
        message(FATAL_ERROR "'${name}' exited with ${run_code}: ${run_err}")
    endif()
    if(NOT run_out STREQUAL "${expected}\n")
        message(FATAL_ERROR "'${name}' printed '${run_out}', expected '${expected}\\n'")
    endif()
endfunction()

function(cache_entries out)
    file(GLOB entries "${cache_dir}/gen-c/*/*.c")
    set(${out} "${entries}" PARENT_SCOPE)
endfunction()

write_program("first")
build_and_run(first "first")

cache_entries(entries)
list(LENGTH entries count)
if(count EQUAL 0)
    message(FATAL_ERROR "the build cache is empty after a successful build")
endif()

build_and_run(second "first")

cache_entries(entries)
list(LENGTH entries count)
if(NOT count EQUAL 1)
    message(FATAL_ERROR "a cached rebuild added entries (${count} files, expected 1)")
endif()

write_program("second")
build_and_run(third "second")

cache_entries(entries)
list(LENGTH entries count)
if(NOT count EQUAL 2)
    message(FATAL_ERROR "an edited source did not create a new entry (${count} files, expected 2)")
endif()

set(executable "${WORK_DIR}/no_cache")
execute_process(
    COMMAND ${CMAKE_COMMAND} -E env "MOSAIC_CACHE=off"
        "${MOSAIC}" build "${source}" -o "${executable}"
    OUTPUT_VARIABLE build_out
    ERROR_VARIABLE build_err
    RESULT_VARIABLE build_code
)
if(NOT build_code EQUAL 0)
    message(FATAL_ERROR "MOSAIC_CACHE=off build failed (${build_code}): ${build_err}${build_out}")
endif()

execute_process(
    COMMAND "${executable}"
    OUTPUT_VARIABLE run_out
    ERROR_VARIABLE run_err
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0)
    message(FATAL_ERROR "the MOSAIC_CACHE=off binary exited with ${run_code}: ${run_err}")
endif()
if(NOT run_out STREQUAL "second\n")
    message(FATAL_ERROR "the MOSAIC_CACHE=off binary printed '${run_out}', expected 'second\\n'")
endif()

cache_entries(entries)
list(LENGTH entries count)
if(NOT count EQUAL 2)
    message(FATAL_ERROR "MOSAIC_CACHE=off wrote to the cache (${count} files, expected 2)")
endif()
