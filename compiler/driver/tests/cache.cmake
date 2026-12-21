cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "cache.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

set(cache_dir "${WORK_DIR}/cache")
set(source "${WORK_DIR}/program.mos")
set(c_project "${WORK_DIR}/csources")

function(write_program text)
    file(WRITE "${source}" "module cache_test;\n\nfn main() -> i32 {\n    print(\"${text}\");\n    return 0;\n}\n")
endfunction()

function(run_executable name expected)
    set(executable "${WORK_DIR}/${name}")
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

function(build_cached name expected)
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

    run_executable("${name}" "${expected}")
endfunction()

function(build_c_project name expected directory)
    set(executable "${WORK_DIR}/${name}")

    execute_process(
        COMMAND ${CMAKE_COMMAND} -E env "MOSAIC_CACHE=${cache_dir}"
            "${MOSAIC}" build -o "${executable}"
        WORKING_DIRECTORY "${directory}"
        OUTPUT_VARIABLE build_out
        ERROR_VARIABLE build_err
        RESULT_VARIABLE build_code
    )
    if(NOT build_code EQUAL 0)
        message(FATAL_ERROR "C project build '${name}' failed (${build_code}): ${build_err}${build_out}")
    endif()

    run_executable("${name}" "${expected}")
endfunction()

function(cache_entries out)
    file(GLOB entries "${cache_dir}/gen-c/*/*.c")
    set(${out} "${entries}" PARENT_SCOPE)
endfunction()

function(object_entries out)
    file(GLOB entries "${cache_dir}/obj/*/*.o")
    set(${out} "${entries}" PARENT_SCOPE)
endfunction()

function(pch_entries out)
    file(GLOB entries "${cache_dir}/pch/*/*.pch")
    set(${out} "${entries}" PARENT_SCOPE)
endfunction()

function(count_entries kind out)
    if(kind STREQUAL "cache")
        cache_entries(entries)
    elseif(kind STREQUAL "pch")
        pch_entries(entries)
    else()
        object_entries(entries)
    endif()
    list(LENGTH entries count)
    set(${out} "${count}" PARENT_SCOPE)
endfunction()

function(write_c_project answer)
    file(MAKE_DIRECTORY "${c_project}/include")
    file(MAKE_DIRECTORY "${c_project}/src")

    file(WRITE "${c_project}/include/native.h"
        "#ifndef NATIVE_H\n#define NATIVE_H\n#define NATIVE_ANSWER ${answer}\n"
        "int native_answer(void);\n#endif\n"
    )

    file(WRITE "${c_project}/src/native.c"
        "#include \"native.h\"\n\nint native_answer(void) {\n    return NATIVE_ANSWER;\n}\n"
    )

    file(WRITE "${c_project}/mosaic.toml" [=[
[package]
name = "csources"

[c.native]
headers = ["include/native.h"]
sources = ["src/native.c"]
include_dirs = ["include"]
standard = "c11"
]=])

    file(WRITE "${c_project}/src/main.mos" [=[
module main;
import c "native.h" as native;
fn main() {
    print(unsafe { native.native_answer() });
}
]=])
endfunction()

function(write_value_project answer)
    set(directory "${WORK_DIR}/headers")
    file(MAKE_DIRECTORY "${directory}/include")
    file(MAKE_DIRECTORY "${directory}/src")

    file(WRITE "${directory}/include/value.h"
        "#ifndef VALUE_H\n#define VALUE_H\n#define IMPORTED_VALUE ${answer}\n"
        "static inline int imported_value(void) { return IMPORTED_VALUE; }\n#endif\n"
    )

    file(WRITE "${directory}/mosaic.toml" [=[
[package]
name = "header_probe"

[c.value]
headers = ["include/value.h"]
include_dirs = ["include"]
standard = "c11"
]=])

    file(WRITE "${directory}/src/main.mos" [=[
module main;
import c "value.h" as value;
fn main() {
    print(unsafe { value.imported_value() });
}
]=])
endfunction()

write_program("first")
build_cached(first "first")

count_entries(cache gen_count)
if(gen_count EQUAL 0)
    message(FATAL_ERROR "the generated-C cache is empty after a successful build")
endif()

count_entries(object object_count)
if(object_count EQUAL 0)
    message(FATAL_ERROR "the object cache is empty after a successful build")
endif()

count_entries(pch pch_count)
if(pch_count EQUAL 0)
    message(FATAL_ERROR "the PCH cache is empty after a successful build")
endif()

build_cached(second "first")

count_entries(cache gen_count)
if(NOT gen_count EQUAL 1)
    message(FATAL_ERROR "a cached rebuild added generated C (${gen_count} files, expected 1)")
endif()

count_entries(object new_object_count)
if(NOT new_object_count EQUAL object_count)
    message(FATAL_ERROR "a cached rebuild added objects (${new_object_count} files, expected ${object_count})")
endif()

count_entries(pch new_pch_count)
if(NOT new_pch_count EQUAL pch_count)
    message(FATAL_ERROR "a cached rebuild added PCH files (${new_pch_count}, expected ${pch_count})")
endif()

write_program("second")
build_cached(third "second")

count_entries(cache gen_count)
if(NOT gen_count EQUAL 2)
    message(FATAL_ERROR "an edited source did not create new generated C (${gen_count} files, expected 2)")
endif()

count_entries(object new_object_count)
if(NOT new_object_count GREATER object_count)
    message(FATAL_ERROR "an edited source did not create a new object (${new_object_count} files, was ${object_count})")
endif()

set(object_count "${new_object_count}")

write_c_project(41)
build_c_project(c_first "41" "${c_project}")

count_entries(object c_object_count)
if(NOT c_object_count GREATER object_count)
    message(FATAL_ERROR "a C build did not create objects (${c_object_count} files, was ${object_count})")
endif()

write_c_project(42)
build_c_project(c_second "42" "${c_project}")

count_entries(object new_c_object_count)
if(NOT new_c_object_count GREATER c_object_count)
    message(FATAL_ERROR "an edited C header did not create a new object (${new_c_object_count} files, was ${c_object_count})")
endif()

set(object_count "${new_c_object_count}")

write_value_project(41)
build_c_project(headers_first "41" "${WORK_DIR}/headers")

count_entries(object header_object_count)
if(NOT header_object_count GREATER object_count)
    message(FATAL_ERROR "a C header build did not create objects (${header_object_count} files, was ${object_count})")
endif()

write_value_project(42)
build_c_project(headers_second "42" "${WORK_DIR}/headers")

count_entries(object new_header_object_count)
if(NOT new_header_object_count GREATER header_object_count)
    message(FATAL_ERROR "an edited imported header did not create a new object (${new_header_object_count} files, was ${header_object_count})")
endif()

count_entries(pch new_pch_count)
if(NOT new_pch_count GREATER pch_count)
    message(FATAL_ERROR "an edited imported header did not create a new PCH (${new_pch_count}, was ${pch_count})")
endif()

set(object_count "${new_header_object_count}")
count_entries(cache gen_count)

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

run_executable(no_cache "second")

count_entries(cache new_gen_count)
if(NOT new_gen_count EQUAL gen_count)
    message(FATAL_ERROR "MOSAIC_CACHE=off wrote generated C (${new_gen_count} files, expected ${gen_count})")
endif()

count_entries(object new_object_count)
if(NOT new_object_count EQUAL object_count)
    message(FATAL_ERROR "MOSAIC_CACHE=off wrote objects (${new_object_count} files, expected ${object_count})")
endif()
