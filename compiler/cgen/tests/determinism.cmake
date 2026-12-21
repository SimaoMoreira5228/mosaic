cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC PROGRAM WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "determinism.cmake needs -D${required}=...")
    endif()
endforeach()

file(MAKE_DIRECTORY ${WORK_DIR})

set(profile_args "")
if(DEFINED PROFILE_ARGS)
    separate_arguments(profile_args NATIVE_COMMAND "${PROFILE_ARGS}")
endif()

foreach(run first second)
    execute_process(
        COMMAND ${MOSAIC} emit-c ${profile_args} ${PROGRAM} -o ${WORK_DIR}/${run}.c
        RESULT_VARIABLE code
    )
    if(NOT code EQUAL 0)
        message(FATAL_ERROR "emit-c failed for ${PROGRAM} (${code})")
    endif()
endforeach()

execute_process(
    COMMAND ${CMAKE_COMMAND} -E compare_files ${WORK_DIR}/first.c ${WORK_DIR}/second.c
    RESULT_VARIABLE same
)
if(NOT same EQUAL 0)
    message(FATAL_ERROR "emit-c output differs between runs for ${PROGRAM}")
endif()
