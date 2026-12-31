cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC CC PROGRAM EXPECTED WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "sanitized.cmake needs -D${required}=...")
    endif()
endforeach()

file(MAKE_DIRECTORY ${WORK_DIR})

set(include_flags "")
if(DEFINED INCLUDE_DIR)
    set(include_flags -I${INCLUDE_DIR})
endif()

set(extra_sources "")
if(DEFINED C_SOURCES)
    set(extra_sources ${C_SOURCES})
endif()

execute_process(
    COMMAND ${MOSAIC} emit-c ${PROGRAM} -o ${WORK_DIR}/program.c
    RESULT_VARIABLE emit_code
    ERROR_VARIABLE emit_error
)
if(NOT emit_code EQUAL 0)
    message(FATAL_ERROR "emit-c failed for ${PROGRAM} (${emit_code})\n${emit_error}")
endif()

if(DEFINED STD_SUPPORT_DIR)
    file(READ ${WORK_DIR}/program.c emitted_program)
    file(GLOB support_sources "${STD_SUPPORT_DIR}/*.c")
    foreach(support_source IN LISTS support_sources)
        get_filename_component(support_name ${support_source} NAME_WE)
        if(emitted_program MATCHES "#include \"${support_name}\\.h\"")
            list(APPEND include_flags -I${STD_SUPPORT_DIR})
            list(APPEND extra_sources ${support_source})
        endif()
    endforeach()
endif()

execute_process(
    COMMAND ${CC} -g -fsanitize=address,undefined -fno-sanitize-recover=undefined
        ${include_flags} ${WORK_DIR}/program.c ${extra_sources} -o ${WORK_DIR}/program -lm
    RESULT_VARIABLE compile_code
    ERROR_VARIABLE compile_error
)
if(NOT compile_code EQUAL 0)
    message(FATAL_ERROR "sanitized compile failed (${compile_code})\n${compile_error}")
endif()

execute_process(
    COMMAND ${WORK_DIR}/program
    OUTPUT_VARIABLE actual_out
    ERROR_VARIABLE actual_err
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0)
    message(FATAL_ERROR "sanitized run failed (${run_code})\n${actual_err}")
endif()

file(READ ${EXPECTED} expected_out)
if(NOT actual_out STREQUAL expected_out)
    message(FATAL_ERROR "stdout differs\n--- expected\n${expected_out}\n--- actual\n${actual_out}")
endif()
