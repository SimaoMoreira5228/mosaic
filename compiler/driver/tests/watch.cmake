cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "watch.cmake needs -D${required}=...")
    endif()
endforeach()

set(project "${WORK_DIR}/project")
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${project}")

set(log "${WORK_DIR}/watch.log")
set(source "${project}/main.mos")

set(program [=[
@reloadable
module shapes;

struct Point {
    x: i32;
    y: i32;
}

fn main() {
    print(1);
}
]=])
file(WRITE "${source}" "${program}")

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

function(pause seconds)
    execute_process(COMMAND sh -c "sleep ${seconds}" TIMEOUT 10)
endfunction()

pause(1)
string(REPLACE "print(1);" "print(2);" second "${program}")
file(WRITE "${source}" "${second}")

pause(1)
string(REPLACE "x: i32;" "x: i64;" third "${second}")
file(WRITE "${source}" "${third}")

pause(1)
execute_process(COMMAND sh -c "kill ${watch_pid} 2>/dev/null || true" TIMEOUT 10)
execute_process(
    COMMAND sh -c "i=0; while kill -0 ${watch_pid} 2>/dev/null && [ $i -lt 100 ]; do sleep 0.05; i=$((i + 1)); done"
    TIMEOUT 10
)

file(READ "${log}" output)

foreach(needle IN ITEMS "\n1\n" "\n2\n")
    string(FIND "${output}" "${needle}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "watch output is missing '${needle}':\n${output}")
    endif()
endforeach()

string(REGEX MATCHALL "changed layout" layout_notes "${output}")
list(LENGTH layout_notes layout_note_count)
if(NOT layout_note_count EQUAL 1)
    message(FATAL_ERROR "expected exactly one changed-layout note, got ${layout_note_count}:\n${output}")
endif()

string(FIND "${output}" "note: type `Point` in module `shapes` changed layout; restarting" note_text)
if(note_text EQUAL -1)
    message(FATAL_ERROR "watch did not name the changed type:\n${output}")
endif()

string(FIND "${output}" "\n2\n" second_output)
string(FIND "${output}" "changed layout" note_output)
if(second_output EQUAL -1 OR note_output LESS second_output)
    message(FATAL_ERROR "layout note was printed before the unchanged-layout rerun:\n${output}")
endif()
