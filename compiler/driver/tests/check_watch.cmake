cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "check_watch.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

set(source "${WORK_DIR}/main.mos")
set(log "${WORK_DIR}/check.log")
set(good "module app;\nfn main() { print(1); }\n")
set(bad "module app;\nfn main() { let x: i32 = true; }\n")
file(WRITE "${source}" "${good}")

execute_process(
    COMMAND sh -c "\"$0\" check --watch --watch-interval-ms 20 \"$1\" > \"$2\" 2>&1 & echo $!"
        "${MOSAIC}" "${source}" "${log}"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE watch_pid
    ERROR_VARIABLE watch_start_error
    RESULT_VARIABLE watch_start_result
    TIMEOUT 10
)
string(STRIP "${watch_pid}" watch_pid)
if(NOT watch_start_result EQUAL 0 OR watch_pid STREQUAL "")
    message(FATAL_ERROR "could not start mosaic check --watch: ${watch_start_error}")
endif()

function(pause seconds)
    execute_process(COMMAND sh -c "sleep ${seconds}" TIMEOUT 10)
endfunction()

pause(1)
file(WRITE "${source}" "${bad}")
pause(1)
file(WRITE "${source}" "${good}")
pause(1)
execute_process(COMMAND sh -c "kill ${watch_pid} 2>/dev/null || true" TIMEOUT 10)

file(READ "${log}" output)

string(FIND "${output}" "E-TYPE-MISMATCH" error_at)
if(error_at EQUAL -1)
    message(FATAL_ERROR "check --watch did not report the introduced error:\n${output}")
endif()
string(FIND "${output}" "check failed" failed_at)
if(failed_at EQUAL -1)
    message(FATAL_ERROR "check --watch did not report a failed run:\n${output}")
endif()
string(FIND "${output}" "check ok" first_ok)
if(first_ok EQUAL -1)
    message(FATAL_ERROR "check --watch never reported a clean run:\n${output}")
endif()
string(FIND "${output}" "check ok" second_ok REVERSE)
if(second_ok EQUAL -1 OR second_ok LESS error_at)
    message(FATAL_ERROR "check --watch did not recover after the fix:\n${output}")
endif()
