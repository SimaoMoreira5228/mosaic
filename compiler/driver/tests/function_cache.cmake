cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "function_cache.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")

set(cache_dir "${WORK_DIR}/cache")
set(source "${WORK_DIR}/src/main.mos")
file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"function_cache\"\n")

function(write_program two_body)
    file(WRITE "${source}" "module main;\n\nfn one() -> i32 { return 1; }\nfn two() -> i32 { return ${two_body}; }\nfn three() -> i32 { return 3; }\n\nfn main() { print(one() + two() + three()); }\n")
endfunction()

function(cached_build out_var)
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E env "MOSAIC_CACHE=${cache_dir}"
            "${MOSAIC}" build -o "${WORK_DIR}/demo" --c-units function --timings
        WORKING_DIRECTORY "${WORK_DIR}"
        OUTPUT_VARIABLE build_out
        ERROR_VARIABLE build_err
        RESULT_VARIABLE build_code
    )
    if(NOT build_code EQUAL 0)
        message(FATAL_ERROR "cached build failed (${build_code}): ${build_err}${build_out}")
    endif()
    file(WRITE "${WORK_DIR}/timings.txt" "${build_err}")

    execute_process(
        COMMAND "${WORK_DIR}/demo"
        OUTPUT_VARIABLE run_out
        ERROR_VARIABLE run_err
        RESULT_VARIABLE run_code
    )
    if(NOT run_code EQUAL 0)
        message(FATAL_ERROR "program failed (${run_code}): ${run_err}")
    endif()
    set(${out_var} "${run_out}" PARENT_SCOPE)
endfunction()

function(object_entries out_var)
    file(GLOB entries "${cache_dir}/obj/*/*.o")
    set(${out_var} "${entries}" PARENT_SCOPE)
endfunction()

write_program(2)
cached_build(first_out)
if(NOT first_out STREQUAL "6\n")
    message(FATAL_ERROR "first build printed '${first_out}', expected '6\\n'")
endif()

object_entries(first_objects)
list(LENGTH first_objects first_count)
if(first_count LESS 5)
    message(FATAL_ERROR "expected a per-function object set, found ${first_count} objects")
endif()

set(first_hashes "")
foreach(object IN LISTS first_objects)
    file(SHA256 "${object}" hash)
    list(APPEND first_hashes "${object}|${hash}")
endforeach()

cached_build(second_out)
if(NOT second_out STREQUAL "6\n")
    message(FATAL_ERROR "no-change build printed '${second_out}', expected '6\\n'")
endif()

object_entries(second_objects)
list(LENGTH second_objects second_count)
if(NOT second_count EQUAL first_count)
    message(FATAL_ERROR "a no-change build added objects (${second_count} vs ${first_count})")
endif()

foreach(entry IN LISTS first_hashes)
    string(REPLACE "|" ";" parts "${entry}")
    list(GET parts 0 object)
    list(GET parts 1 expected_hash)
    file(SHA256 "${object}" actual_hash)
    if(NOT actual_hash STREQUAL expected_hash)
        message(FATAL_ERROR "a no-change build rewrote cached object ${object}")
    endif()
endforeach()

write_program(20)
cached_build(third_out)
if(NOT third_out STREQUAL "24\n")
    message(FATAL_ERROR "edited build printed '${third_out}', expected '24\\n'")
endif()

object_entries(third_objects)
list(LENGTH third_objects third_count)
math(EXPR expected_count "${first_count} + 1")
if(NOT third_count EQUAL expected_count)
    message(FATAL_ERROR "a one-function edit created ${third_count} objects, expected ${expected_count}")
endif()

foreach(object IN LISTS first_objects)
    if(NOT EXISTS "${object}")
        message(FATAL_ERROR "a cached object disappeared after the edit: ${object}")
    endif()
    file(SHA256 "${object}" actual_hash)
    list(FIND first_hashes "${object}|${actual_hash}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "an unchanged function object was rewritten: ${object}")
    endif()
endforeach()
