foreach(required MOSAIC PROGRAM WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "determinism.cmake needs -D${required}=...")
    endif()
endforeach()

file(MAKE_DIRECTORY ${WORK_DIR})

foreach(run first second)
    execute_process(
        COMMAND ${MOSAIC} emit-c ${PROGRAM} -o ${WORK_DIR}/${run}.c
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
