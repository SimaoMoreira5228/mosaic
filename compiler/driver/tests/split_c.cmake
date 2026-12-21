cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR CC)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "split_c.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")

set(project "${WORK_DIR}/project")
file(WRITE "${project}/mosaic.toml" "[package]\nname = \"split_probe\"\n")
file(WRITE "${project}/src/main.mos" "module main;\nimport util;\nimport util.io;\nimport util_io;\n@export(\"c_total\") pub fn total() -> i32 { return util.answer() + io.answer() + util_io.answer(); }\nfn main() { print(total()); }\n")
file(WRITE "${project}/src/util.mos" "module util;\npub fn answer() -> i32 { return 7; }\n")
file(WRITE "${project}/src/io.mos" "module util.io;\npub fn answer() -> i32 { return 4; }\n")
file(WRITE "${project}/src/flat.mos" "module util_io;\npub fn answer() -> i32 { return 3; }\n")

function(emit_split directory)
    execute_process(
        COMMAND "${MOSAIC}" emit-c --split "${directory}"
        WORKING_DIRECTORY "${project}"
        OUTPUT_VARIABLE emit_out
        ERROR_VARIABLE emit_err
        RESULT_VARIABLE emit_code
    )
    if(NOT emit_code EQUAL 0)
        message(FATAL_ERROR "emit-c --split failed (${emit_code}): ${emit_err}${emit_out}")
    endif()
    if(NOT emit_out STREQUAL "")
        message(FATAL_ERROR "emit-c --split wrote to stdout: ${emit_out}")
    endif()
endfunction()

emit_split("${WORK_DIR}/first")
emit_split("${WORK_DIR}/second")

file(GLOB first_modules "${WORK_DIR}/first/module_*.c")
list(LENGTH first_modules first_module_count)
if(first_module_count LESS 2)
    message(FATAL_ERROR "expected a module file per source module, found ${first_module_count}")
endif()

foreach(file shared.h shared.c exports.c program.c)
    if(NOT EXISTS "${WORK_DIR}/first/${file}")
        message(FATAL_ERROR "split output is missing ${file}")
    endif()

    file(SHA256 "${WORK_DIR}/first/${file}" first_hash)
    file(SHA256 "${WORK_DIR}/second/${file}" second_hash)
    if(NOT first_hash STREQUAL second_hash)
        message(FATAL_ERROR "${file} is not deterministic across runs")
    endif()
endforeach()

set(main_modules 0)
foreach(module IN LISTS first_modules)
    get_filename_component(name "${module}" NAME)
    if(NOT EXISTS "${WORK_DIR}/second/${name}")
        message(FATAL_ERROR "second split run is missing ${name}")
    endif()

    file(SHA256 "${module}" first_hash)
    file(SHA256 "${WORK_DIR}/second/${name}" second_hash)
    if(NOT first_hash STREQUAL second_hash)
        message(FATAL_ERROR "${name} is not deterministic across runs")
    endif()

    file(READ "${module}" module_text)
    string(FIND "${module_text}" "#include \"shared.h\"" include_at)
    if(NOT include_at EQUAL 0)
        message(FATAL_ERROR "${name} does not start with #include \"shared.h\"")
    endif()

    string(FIND "${module_text}" "int main(void)" main_at)
    if(NOT main_at EQUAL -1)
        math(EXPR main_modules "${main_modules} + 1")
    endif()
endforeach()

if(NOT main_modules EQUAL 1)
    message(FATAL_ERROR "expected exactly one module to own main, found ${main_modules}")
endif()

set(separate_sources "${WORK_DIR}/first/shared.c" ${first_modules} "${WORK_DIR}/first/exports.c")

execute_process(
    COMMAND "${CC}" -std=c11 -O0 -o "${WORK_DIR}/separate" ${separate_sources}
    OUTPUT_VARIABLE separate_cc_out
    ERROR_VARIABLE separate_cc_err
    RESULT_VARIABLE separate_cc_code
)
if(NOT separate_cc_code EQUAL 0)
    message(FATAL_ERROR "separate translation units failed to link (${separate_cc_code}): ${separate_cc_err}${separate_cc_out}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/separate"
    OUTPUT_VARIABLE separate_out
    ERROR_VARIABLE separate_err
    RESULT_VARIABLE separate_code
)
if(NOT separate_code EQUAL 0)
    message(FATAL_ERROR "separate-unit program exited with ${separate_code}: ${separate_err}")
endif()
if(NOT separate_out STREQUAL "14\n")
    message(FATAL_ERROR "separate-unit program printed '${separate_out}', expected '14\\n'")
endif()

execute_process(
    COMMAND "${CC}" -std=c11 -O0 -o "${WORK_DIR}/program" "${WORK_DIR}/first/program.c"
    OUTPUT_VARIABLE cc_out
    ERROR_VARIABLE cc_err
    RESULT_VARIABLE cc_code
)
if(NOT cc_code EQUAL 0)
    message(FATAL_ERROR "compiling program.c failed (${cc_code}): ${cc_err}${cc_out}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/program"
    OUTPUT_VARIABLE run_out
    ERROR_VARIABLE run_err
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0)
    message(FATAL_ERROR "split program exited with ${run_code}: ${run_err}")
endif()
if(NOT run_out STREQUAL "14\n")
    message(FATAL_ERROR "split program printed '${run_out}', expected '14\\n'")
endif()

execute_process(
    COMMAND "${MOSAIC}" emit-c -o "${WORK_DIR}/whole.c"
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE whole_out
    ERROR_VARIABLE whole_err
    RESULT_VARIABLE whole_code
)
if(NOT whole_code EQUAL 0)
    message(FATAL_ERROR "whole-program emit failed (${whole_code}): ${whole_err}${whole_out}")
endif()

execute_process(
    COMMAND "${CC}" -std=c11 -O0 -o "${WORK_DIR}/whole" "${WORK_DIR}/whole.c"
    OUTPUT_VARIABLE whole_cc_out
    ERROR_VARIABLE whole_cc_err
    RESULT_VARIABLE whole_cc_code
)
if(NOT whole_cc_code EQUAL 0)
    message(FATAL_ERROR "compiling whole.c failed (${whole_cc_code}): ${whole_cc_err}${whole_cc_out}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/whole"
    OUTPUT_VARIABLE whole_run_out
    RESULT_VARIABLE whole_run_code
)
if(NOT whole_run_code EQUAL 0 OR NOT whole_run_out STREQUAL "14\n")
    message(FATAL_ERROR "whole-program output was '${whole_run_out}' (${whole_run_code})")
endif()
