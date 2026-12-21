cmake_minimum_required(VERSION 3.25)

# NOTE: Invoked by ctest in script mode; skips when tree-sitter or node is absent.

if(NOT DEFINED TREE_SITTER OR NOT EXISTS "${TREE_SITTER}")
    unset(TREE_SITTER)
    unset(TREE_SITTER CACHE)
    find_program(TREE_SITTER tree-sitter)
endif()
if(NOT TREE_SITTER)
    message(STATUS "tree-sitter not found; skipping Mosaic tree-sitter parse test")
    return()
endif()

find_program(MOSAIC_NODE_EXECUTABLE node)
if(NOT MOSAIC_NODE_EXECUTABLE)
    message(STATUS "node not found; skipping Mosaic tree-sitter parse test")
    return()
endif()

if(NOT DEFINED GRAMMAR_DIR)
    message(FATAL_ERROR "GRAMMAR_DIR is required")
endif()
if(NOT DEFINED SOURCE_DIR)
    message(FATAL_ERROR "SOURCE_DIR is required")
endif()
if(NOT DEFINED WORK_DIR)
    set(WORK_DIR "${GRAMMAR_DIR}/.scratch")
endif()

file(MAKE_DIRECTORY "${WORK_DIR}")
file(COPY
    "${GRAMMAR_DIR}/grammar.js"
    "${GRAMMAR_DIR}/tree-sitter.json"
    DESTINATION "${WORK_DIR}"
)

execute_process(
    COMMAND "${TREE_SITTER}" generate
    WORKING_DIRECTORY "${WORK_DIR}"
    RESULT_VARIABLE generate_result
    OUTPUT_VARIABLE generate_output
    ERROR_VARIABLE generate_error
)
if(NOT generate_result EQUAL 0)
    message(FATAL_ERROR
        "tree-sitter generate failed (${generate_result}):\n"
        "${generate_output}\n${generate_error}")
endif()

file(REMOVE_RECURSE "${WORK_DIR}/test")
file(COPY "${GRAMMAR_DIR}/test" DESTINATION "${WORK_DIR}")
execute_process(
    COMMAND "${TREE_SITTER}" test
    WORKING_DIRECTORY "${WORK_DIR}"
    RESULT_VARIABLE corpus_result
    OUTPUT_VARIABLE corpus_output
    ERROR_VARIABLE corpus_error
)
if(NOT corpus_result EQUAL 0)
    message(FATAL_ERROR
        "tree-sitter corpus test failed (${corpus_result}):\n"
        "${corpus_output}\n${corpus_error}")
endif()

file(GLOB acceptance_files
    "${SOURCE_DIR}/compiler/interp/tests/golden/*.mos"
    "${SOURCE_DIR}/compiler/c-import/tests/*.mos"
)
list(SORT acceptance_files)
list(LENGTH acceptance_files file_count)
if(file_count EQUAL 0)
    message(FATAL_ERROR "no .mos acceptance files found under ${SOURCE_DIR}/compiler")
endif()

set(failures)
foreach(source IN LISTS acceptance_files)
    execute_process(
        COMMAND "${TREE_SITTER}" parse --quiet "${source}"
        WORKING_DIRECTORY "${WORK_DIR}"
        RESULT_VARIABLE parse_result
        OUTPUT_VARIABLE parse_output
        ERROR_VARIABLE parse_error
    )
    if(NOT parse_result EQUAL 0)
        list(APPEND failures "${source}")
        string(APPEND failure_details "\n${parse_error}")
    endif()
endforeach()

if(failures)
    list(LENGTH failures failure_count)
    string(REPLACE ";" "\n  " failure_list "${failures}")
    message(FATAL_ERROR
        "tree-sitter found ERROR or MISSING nodes in ${failure_count} of ${file_count} files:\n  ${failure_list}\n${failure_details}")
endif()

message(STATUS "tree-sitter parsed ${file_count} Mosaic files without ERROR or MISSING nodes")
