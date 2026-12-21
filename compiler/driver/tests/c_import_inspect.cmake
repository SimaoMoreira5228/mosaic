cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "c_import_inspect.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"inspect_probe\"\n\n[c.native]\nheaders = [\"native.h\"]\ninclude_dirs = [\".\"]\ndefines = [\"NATIVE_VALUE=7\"]\n")
file(WRITE "${WORK_DIR}/native.h" "#define NATIVE_CONST 7\nint native_answer(void);\n")

execute_process(
    COMMAND "${MOSAIC}" c-import inspect native
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE alias_out
    ERROR_VARIABLE alias_err
    RESULT_VARIABLE alias_code
)
if(NOT alias_code EQUAL 0)
    message(FATAL_ERROR "inspect by alias failed: ${alias_err}")
endif()
if(NOT alias_out MATCHES "pub fn native_answer\\(\\) -> c_int;")
    message(FATAL_ERROR "inspect did not print the imported function: ${alias_out}")
endif()
if(NOT alias_out MATCHES "pub const NATIVE_CONST: c_int = 7;")
    message(FATAL_ERROR "inspect did not print the imported constant: ${alias_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-import inspect native.h
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE header_out
    ERROR_VARIABLE header_err
    RESULT_VARIABLE header_code
)
if(NOT header_code EQUAL 0)
    message(FATAL_ERROR "inspect by header failed: ${header_err}")
endif()
if(NOT header_out MATCHES "pub fn native_answer")
    message(FATAL_ERROR "inspect by header did not print the function: ${header_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-import inspect missing
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE missing_out
    ERROR_VARIABLE missing_err
    RESULT_VARIABLE missing_code
)
if(missing_code EQUAL 0)
    message(FATAL_ERROR "inspect accepted an unknown library: ${missing_out}")
endif()
if(NOT missing_err MATCHES "no `\\[c\\.\\*\\]` entry named `missing`")
    message(FATAL_ERROR "inspect gave the wrong unknown-library error: ${missing_err}")
endif()
