cmake_minimum_required(VERSION 3.25)

file(MAKE_DIRECTORY ${WORK_DIR})
file(COPY_FILE ${INPUT} ${WORK_DIR}/subject.mos)

execute_process(COMMAND ${MOSAIC} fmt ${WORK_DIR}/subject.mos RESULT_VARIABLE rewrite_result)
if(NOT rewrite_result EQUAL 0)
    message(FATAL_ERROR "mosaic fmt failed with ${rewrite_result}")
endif()

execute_process(
    COMMAND ${CMAKE_COMMAND} -E compare_files ${WORK_DIR}/subject.mos ${EXPECTED}
    RESULT_VARIABLE compare_result
)
if(NOT compare_result EQUAL 0)
    message(FATAL_ERROR "rewritten file differs from ${EXPECTED}")
endif()

execute_process(COMMAND ${MOSAIC} fmt --check ${WORK_DIR}/subject.mos RESULT_VARIABLE check_result)
if(NOT check_result EQUAL 0)
    message(FATAL_ERROR "mosaic fmt --check reports a rewritten file as unformatted")
endif()
