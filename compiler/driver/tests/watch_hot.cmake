cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "watch_hot.cmake needs -D${required}=...")
    endif()
endforeach()

set(project "${WORK_DIR}/project")
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${project}/src")

set(source "${project}/src/main.mos")
file(WRITE "${project}/mosaic.toml" "[package]\nname = \"watch_hot\"\n")

set(first_source [=[
@reloadable
module hot;

@repr(C)
@state
pub struct Counter {
    value: i64;
}

@export("mosaic_reload")
pub fn reload(state: &mut Counter) -> i32 {
    state.value += 1;
    print(state.value);
    return 0;
}
]=])

set(second_source [=[
@reloadable
module hot;

@repr(C)
@state
pub struct Counter {
    value: i64;
}

@export("mosaic_reload")
pub fn reload(state: &mut Counter) -> i32 {
    state.value += 2;
    print(state.value);
    return 0;
}
]=])

set(third_source [=[
@reloadable
module hot;

@repr(C)
@state
pub struct Counter {
    value: i32;
}

@export("mosaic_reload")
pub fn reload(state: &mut Counter) -> i32 {
    state.value += 1;
    print(state.value);
    return 0;
}
]=])

file(WRITE "${source}" "${first_source}")

set(log "${WORK_DIR}/watch.log")
file(WRITE "${log}" "")

execute_process(
    COMMAND sh -c "\"$0\" run --watch --watch-interval-ms 20 \"$1\" > \"$2\" 2>&1 & echo $!"
        "${MOSAIC}" "${source}" "${log}"
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE watch_pid
    ERROR_VARIABLE watch_start_error
    RESULT_VARIABLE watch_start_result
    TIMEOUT 10
)
string(STRIP "${watch_pid}" watch_pid)
if(NOT watch_start_result EQUAL 0 OR watch_pid STREQUAL "")
    message(FATAL_ERROR "could not start mosaic run --watch: ${watch_start_error}")
endif()

function(wait_for needle limit)
    set(attempt 0)
    while(attempt LESS limit)
        if(EXISTS "${log}")
            file(READ "${log}" text)
            string(FIND "${text}" "${needle}" at)
            if(NOT at EQUAL -1)
                return()
            endif()
        endif()
        execute_process(COMMAND sh -c "sleep 0.5" TIMEOUT 10)
        math(EXPR attempt "${attempt} + 1")
    endwhile()
    message(FATAL_ERROR "timed out waiting for '${needle}' in:\n${text}")
endfunction()

function(wait_for_after needle offset limit)
    set(attempt 0)
    while(attempt LESS limit)
        if(EXISTS "${log}")
            file(READ "${log}" text)
            string(LENGTH "${text}" total)
            if(total GREATER offset)
                string(SUBSTRING "${text}" ${offset} -1 tail)
                string(FIND "${tail}" "${needle}" at)
                if(NOT at EQUAL -1)
                    return()
                endif()
            endif()
        endif()
        execute_process(COMMAND sh -c "sleep 0.5" TIMEOUT 10)
        math(EXPR attempt "${attempt} + 1")
    endwhile()
    message(FATAL_ERROR "timed out waiting for '${needle}' after the restart line in:\n${text}")
endfunction()

wait_for("\n1\n" 60)

file(WRITE "${source}" "${second_source}")
wait_for("\n3\n" 60)

file(WRITE "${source}" "${third_source}")
wait_for("restart: type Counter changed layout" 60)

file(READ "${log}" output)
set(restart_needle "restart: type Counter changed layout")
string(FIND "${output}" "${restart_needle}" restart_at)
string(LENGTH "${restart_needle}" restart_length)
math(EXPR after_restart "${restart_at} + ${restart_length}")
wait_for_after("\n1\n" ${after_restart} 60)

execute_process(COMMAND sh -c "kill ${watch_pid} 2>/dev/null || true" TIMEOUT 10)
execute_process(
    COMMAND sh -c "i=0; while kill -0 ${watch_pid} 2>/dev/null && [ $i -lt 100 ]; do sleep 0.05; i=$((i + 1)); done"
    TIMEOUT 10
)

file(READ "${log}" output)

string(FIND "${output}" "hot watching 1 file(s)" hot_at)
if(hot_at EQUAL -1)
    message(FATAL_ERROR "the watch process did not take the hot path:\n${output}")
endif()

string(FIND "${output}" "\n1\n" initial_at)
string(FIND "${output}" "\n3\n" body_at)
string(FIND "${output}" "${restart_needle}" restart_at)
if(initial_at EQUAL -1 OR body_at EQUAL -1 OR restart_at EQUAL -1)
    message(FATAL_ERROR
        "missing hot-reload output (initial=${initial_at}, body=${body_at}, restart=${restart_at}):\n${output}"
    )
endif()

if(body_at LESS initial_at)
    message(FATAL_ERROR "the body edit ran before the initial reload:\n${output}")
endif()
if(restart_at LESS body_at)
    message(FATAL_ERROR "the restart came before the preserved-state reload:\n${output}")
endif()

string(REGEX MATCHALL "restart: type" restarts "${output}")
list(LENGTH restarts restart_count)
if(NOT restart_count EQUAL 1)
    message(FATAL_ERROR "expected exactly one restart, got ${restart_count}:\n${output}")
endif()

string(LENGTH "${restart_needle}" restart_length)
math(EXPR after_restart "${restart_at} + ${restart_length}")
string(SUBSTRING "${output}" ${after_restart} -1 tail)
string(FIND "${tail}" "\n1\n" fresh_at)
if(fresh_at EQUAL -1)
    message(FATAL_ERROR "the fresh state after the restart did not print 1:\n${output}")
endif()
