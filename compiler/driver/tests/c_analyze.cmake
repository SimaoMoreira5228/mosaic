file(MAKE_DIRECTORY "${WORK_DIR}")
set(source "${WORK_DIR}/sample.c")
file(
    WRITE "${source}"
    [=[
#include <stdlib.h>

struct Point {
    int x;
    int y;
};

enum Kind {
    KIND_A,
    KIND_B
};

static int global_value = 3;
#define ADD(a, b) ((a) + (b))

static int helper(int value) {
    return value + 1;
}

int simple(int value) {
    void* memory = malloc(sizeof(int));
    free(memory);
    return helper(value);
}

int indirect(int (*callback)(int), int value) {
    return callback(value);
}
]=]
)

function(json_get json out)
    string(JSON value ERROR_VARIABLE json_error GET "${json}" ${ARGN})
    if(json_error)
        message(FATAL_ERROR "invalid JSON or missing ${ARGN}: ${json_error}\n${json}")
    endif()
    set(${out} "${value}" PARENT_SCOPE)
endfunction()

execute_process(
    COMMAND "${MOSAIC}" c-analyze --format=json "${source}"
    OUTPUT_VARIABLE json
    ERROR_VARIABLE json_err
    RESULT_VARIABLE json_code
)
if(NOT json_code EQUAL 0)
    message(FATAL_ERROR "c-analyze --format=json failed: ${json_err}")
endif()

string(JSON function_count ERROR_VARIABLE json_error LENGTH "${json}" functions)
if(json_error)
    message(FATAL_ERROR "stdout is not a c-analyze JSON summary: ${json_error}\n${json}")
endif()

set(simple_tier "")
set(indirect_tier "")
if(function_count GREATER 0)
    math(EXPR last_function "${function_count} - 1")
    foreach(index RANGE 0 ${last_function})
        json_get("${json}" function_name functions ${index} name)
        if(function_name STREQUAL "simple")
            json_get("${json}" simple_tier functions ${index} tier)
            string(JSON callee_count ERROR_VARIABLE callee_error
                LENGTH "${json}" functions ${index} callees)
            if(callee_error)
                message(FATAL_ERROR "simple has no callees array: ${callee_error}")
            endif()
            set(callees "")
            if(callee_count GREATER 0)
                math(EXPR last_callee "${callee_count} - 1")
                foreach(callee_index RANGE 0 ${last_callee})
                    json_get("${json}" callee functions ${index} callees ${callee_index})
                    list(APPEND callees "${callee}")
                endforeach()
            endif()
            foreach(callee IN LISTS callees)
                if(callee STREQUAL "helper")
                    set(found_helper TRUE)
                endif()
            endforeach()
            string(JSON allocator_count ERROR_VARIABLE allocator_error
                LENGTH "${json}" functions ${index} allocators)
            if(allocator_error)
                message(FATAL_ERROR "simple has no allocators array: ${allocator_error}")
            endif()
            set(allocators "")
            if(allocator_count GREATER 0)
                math(EXPR last_allocator "${allocator_count} - 1")
                foreach(allocator_index RANGE 0 ${last_allocator})
                    json_get("${json}" allocator functions ${index} allocators ${allocator_index})
                    list(APPEND allocators "${allocator}")
                endforeach()
            endif()
            foreach(allocator IN LISTS allocators)
                if(allocator STREQUAL "malloc")
                    set(found_malloc TRUE)
                endif()
                if(allocator STREQUAL "free")
                    set(found_free TRUE)
                endif()
            endforeach()
        elseif(function_name STREQUAL "indirect")
            json_get("${json}" indirect_tier functions ${index} tier)
        endif()
    endforeach()
endif()

if(NOT simple_tier STREQUAL "A")
    message(FATAL_ERROR "simple should be tier A, got '${simple_tier}'\n${json}")
endif()
if(indirect_tier STREQUAL "A" OR indirect_tier STREQUAL "")
    message(FATAL_ERROR "indirect should not be tier A, got '${indirect_tier}'\n${json}")
endif()
if(NOT found_helper)
    message(FATAL_ERROR "simple does not list helper as a direct callee\n${json}")
endif()
if(NOT found_malloc OR NOT found_free)
    message(FATAL_ERROR "simple does not list malloc and free as allocators\n${json}")
endif()

string(JSON macro_count ERROR_VARIABLE macro_error LENGTH "${json}" macros)
if(macro_error)
    message(FATAL_ERROR "missing macros array: ${macro_error}")
endif()
set(found_macro FALSE)
if(macro_count GREATER 0)
    math(EXPR last_macro "${macro_count} - 1")
    foreach(index RANGE 0 ${last_macro})
        json_get("${json}" macro_name macros ${index} name)
        if(macro_name STREQUAL "ADD")
            json_get("${json}" macro_function_like macros ${index} function_like)
            if(macro_function_like)
                set(found_macro TRUE)
            endif()
        endif()
    endforeach()
endif()
if(NOT found_macro)
    message(FATAL_ERROR "ADD is not listed as a function-like macro\n${json}")
endif()

if(NOT json MATCHES "\"name\": \"global_value\"")
    message(FATAL_ERROR "global_value is missing\n${json}")
endif()
if(NOT json MATCHES "\"name\": \"Point\", \"complete\": true")
    message(FATAL_ERROR "complete struct Point is missing\n${json}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-analyze "${source}"
    OUTPUT_VARIABLE human
    ERROR_VARIABLE human_err
    RESULT_VARIABLE human_code
)
if(NOT human_code EQUAL 0)
    message(FATAL_ERROR "c-analyze human mode failed: ${human_err}")
endif()
string(FIND "${human}" "[tier A]" tier_position)
if(tier_position EQUAL -1)
    message(FATAL_ERROR "human output has no tier marker: ${human}")
endif()
string(FIND "${human}" "allocators: free, malloc" allocator_position)
if(allocator_position EQUAL -1)
    message(FATAL_ERROR "human output has no allocator line: ${human}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-analyze --format=json "${WORK_DIR}/missing.c"
    OUTPUT_VARIABLE missing_out
    ERROR_VARIABLE missing_err
    RESULT_VARIABLE missing_code
)
if(missing_code EQUAL 0)
    message(FATAL_ERROR "c-analyze accepted a missing file")
endif()
string(FIND "${missing_err}" "error:" error_position)
string(FIND "${missing_err}" "missing.c" path_position)
if(error_position EQUAL -1 OR path_position EQUAL -1)
    message(FATAL_ERROR "missing file diagnostic is unclear: ${missing_err}")
endif()

set(broken "${WORK_DIR}/broken.c")
file(WRITE "${broken}" "int broken( {\n")
execute_process(
    COMMAND "${MOSAIC}" c-analyze --format=json "${broken}"
    OUTPUT_VARIABLE broken_out
    ERROR_VARIABLE broken_err
    RESULT_VARIABLE broken_code
)
if(broken_code EQUAL 0)
    message(FATAL_ERROR "c-analyze accepted a file that does not parse")
endif()
string(FIND "${broken_err}" "error:" broken_position)
if(broken_position EQUAL -1)
    message(FATAL_ERROR "parse failure diagnostic is unclear: ${broken_err}")
endif()
