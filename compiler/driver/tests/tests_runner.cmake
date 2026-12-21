cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "tests_runner.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")

set(project "${WORK_DIR}")
file(WRITE "${project}/mosaic.toml" "[package]\nname = \"test_probe\"\n")
set(source "${project}/src/main.mos")

file(WRITE "${source}" [=[
module app;

fn secret() -> i32 {
    return 41;
}

test "adds" {
    assert(secret() + 1 == 42);
    print("hidden output");
}

test "fails" {
    print("why it failed");
    assert(false);
}
]=])

function(test_json_get json out)
    string(JSON value ERROR_VARIABLE json_error GET "${json}" ${ARGN})
    if(json_error)
        message(FATAL_ERROR "invalid test JSON or missing ${ARGN}: ${json_error}\n${json}")
    endif()
    set(${out} "${value}" PARENT_SCOPE)
endfunction()

execute_process(
    COMMAND "${MOSAIC}" test
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE failing_out
    ERROR_VARIABLE failing_err
    RESULT_VARIABLE failing_code
)
if(failing_code EQUAL 0)
    message(FATAL_ERROR "a failing test did not fail the run:\n${failing_out}${failing_err}")
endif()

if(NOT failing_out MATCHES "test app::adds \\.\\.\\. ok")
    message(FATAL_ERROR "passing test was not reported: ${failing_out}${failing_err}")
endif()
if(NOT failing_out MATCHES "test app::fails \\.\\.\\. FAILED")
    message(FATAL_ERROR "failing test was not reported: ${failing_out}${failing_err}")
endif()
if(NOT failing_out MATCHES "1 passed, 1 failed")
    message(FATAL_ERROR "summary is wrong: ${failing_out}${failing_err}")
endif()
if(failing_out MATCHES "hidden output")
    message(FATAL_ERROR "passing test output leaked into the report: ${failing_out}")
endif()
if(NOT failing_err MATCHES "why it failed")
    message(FATAL_ERROR "failing test output was not shown: ${failing_err}")
endif()
if(NOT failing_err MATCHES "assertion failed")
    message(FATAL_ERROR "failing test stderr was not shown: ${failing_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --format=json
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE failing_json
    ERROR_VARIABLE failing_json_err
    RESULT_VARIABLE failing_json_code
)
if(failing_json_code EQUAL 0)
    message(FATAL_ERROR "a failing test run with --format=json passed:\n${failing_json}")
endif()
string(JSON json_case_count ERROR_VARIABLE json_error LENGTH "${failing_json}" cases)
if(json_error)
    message(FATAL_ERROR "test --format=json did not print a JSON run: ${json_error}\n${failing_json}${failing_json_err}")
endif()
if(NOT json_case_count EQUAL 2)
    message(FATAL_ERROR "test --format=json reported ${json_case_count} cases: ${failing_json}")
endif()
test_json_get("${failing_json}" first_module cases 0 module)
test_json_get("${failing_json}" first_name cases 0 name)
test_json_get("${failing_json}" first_status cases 0 status)
test_json_get("${failing_json}" first_exit cases 0 exit_code)
test_json_get("${failing_json}" second_module cases 1 module)
test_json_get("${failing_json}" second_name cases 1 name)
test_json_get("${failing_json}" second_status cases 1 status)
test_json_get("${failing_json}" second_exit cases 1 exit_code)
if(NOT first_module STREQUAL "app" OR NOT first_name STREQUAL "adds" OR
   NOT first_status STREQUAL "passed" OR NOT first_exit EQUAL 0)
    message(FATAL_ERROR "the first JSON case is wrong: ${failing_json}")
endif()
if(NOT second_module STREQUAL "app" OR NOT second_name STREQUAL "fails" OR
   NOT second_status STREQUAL "failed" OR NOT second_exit EQUAL 1)
    message(FATAL_ERROR "the failing JSON case is wrong: ${failing_json}")
endif()
test_json_get("${failing_json}" json_passed passed)
test_json_get("${failing_json}" json_failed failed)
test_json_get("${failing_json}" json_total total)
if(NOT json_passed EQUAL 1 OR NOT json_failed EQUAL 1 OR NOT json_total EQUAL 2)
    message(FATAL_ERROR "the JSON summary counts are wrong: ${failing_json}")
endif()
if(failing_json MATCHES "test app::" OR failing_json MATCHES "passed, ")
    message(FATAL_ERROR "human report lines leaked into JSON mode: ${failing_json}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --jobs 2 --format=json
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE jobs_json_out
    ERROR_VARIABLE jobs_json_err
    RESULT_VARIABLE jobs_json_code
)
if(jobs_json_code EQUAL 0)
    message(FATAL_ERROR "parallel --format=json run with a failing test passed")
endif()
string(JSON jobs_json_count ERROR_VARIABLE jobs_json_error LENGTH "${jobs_json_out}" cases)
if(jobs_json_error)
    message(FATAL_ERROR "parallel --format=json did not print a JSON run: ${jobs_json_error}\n${jobs_json_out}${jobs_json_err}")
endif()
test_json_get("${jobs_json_out}" jobs_first_name cases 0 name)
test_json_get("${jobs_json_out}" jobs_second_name cases 1 name)
if(NOT jobs_json_count EQUAL 2 OR NOT jobs_first_name STREQUAL "adds" OR
   NOT jobs_second_name STREQUAL "fails")
    message(FATAL_ERROR "parallel --format=json changed the case order: ${jobs_json_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --list
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE list_out
    ERROR_VARIABLE list_err
    RESULT_VARIABLE list_code
)
if(NOT list_code EQUAL 0)
    message(FATAL_ERROR "--list failed (${list_code}): ${list_out}${list_err}")
endif()
string(REGEX MATCHALL "app::adds" list_adds "${list_out}")
string(REGEX MATCHALL "app::fails" list_fails "${list_out}")
list(LENGTH list_adds list_adds_count)
list(LENGTH list_fails list_fails_count)
if(NOT list_adds_count EQUAL 1 OR NOT list_fails_count EQUAL 1)
    message(FATAL_ERROR "--list did not print both cases once: ${list_out}${list_err}")
endif()
if(list_out MATCHES "\\.\\.\\." OR list_out MATCHES "hidden output")
    message(FATAL_ERROR "--list ran the tests instead of listing them: ${list_out}${list_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --list --format=json
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE list_json_out
    ERROR_VARIABLE list_json_err
    RESULT_VARIABLE list_json_code
)
if(NOT list_json_code EQUAL 0)
    message(FATAL_ERROR "--list --format=json failed (${list_json_code}): ${list_json_out}${list_json_err}")
endif()
string(JSON list_json_count ERROR_VARIABLE list_json_error LENGTH "${list_json_out}" tests)
if(list_json_error)
    message(FATAL_ERROR "--list --format=json did not print a tests array: ${list_json_error}\n${list_json_out}${list_json_err}")
endif()
if(NOT list_json_count EQUAL 2)
    message(FATAL_ERROR "--list --format=json reported ${list_json_count} tests: ${list_json_out}")
endif()
test_json_get("${list_json_out}" list_first_name tests 0 name)
test_json_get("${list_json_out}" list_second_name tests 1 name)
test_json_get("${list_json_out}" list_first_module tests 0 module)
if(NOT list_first_name STREQUAL "adds" OR NOT list_second_name STREQUAL "fails" OR
   NOT list_first_module STREQUAL "app")
    message(FATAL_ERROR "--list --format=json returned the wrong cases: ${list_json_out}")
endif()
if(list_json_out MATCHES "\"status\"" OR list_json_out MATCHES "\\.\\.\\." OR
   list_json_out MATCHES "hidden output")
    message(FATAL_ERROR "--list --format=json ran tests instead of listing them: ${list_json_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --list --filter adds
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE list_filter_out
    ERROR_VARIABLE list_filter_err
    RESULT_VARIABLE list_filter_code
)
if(NOT list_filter_code EQUAL 0)
    message(FATAL_ERROR "filtered --list failed: ${list_filter_out}${list_filter_err}")
endif()
if(NOT list_filter_out MATCHES "app::adds" OR list_filter_out MATCHES "app::fails")
    message(FATAL_ERROR "--list --filter selected the wrong cases: ${list_filter_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --list --filter no_such_test
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE list_empty_out
    ERROR_VARIABLE list_empty_err
    RESULT_VARIABLE list_empty_code
)
if(NOT list_empty_code EQUAL 0)
    message(FATAL_ERROR "empty --list failed: ${list_empty_out}${list_empty_err}")
endif()
if(NOT list_empty_out MATCHES "no tests found")
    message(FATAL_ERROR "empty --list did not report no tests: ${list_empty_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --jobs 2
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE jobs_out
    ERROR_VARIABLE jobs_err
    RESULT_VARIABLE jobs_code
)
if(jobs_code EQUAL 0)
    message(FATAL_ERROR "parallel run with a failing test passed:\n${jobs_out}${jobs_err}")
endif()
string(REGEX MATCHALL "test app::adds \\.\\.\\. ok" jobs_ok "${jobs_out}")
string(REGEX MATCHALL "test app::fails \\.\\.\\. FAILED" jobs_failed "${jobs_out}")
string(REGEX MATCHALL "why it failed" jobs_reason "${jobs_err}")
list(LENGTH jobs_ok jobs_ok_count)
list(LENGTH jobs_failed jobs_failed_count)
list(LENGTH jobs_reason jobs_reason_count)
if(NOT jobs_ok_count EQUAL 1 OR NOT jobs_failed_count EQUAL 1)
    message(FATAL_ERROR "parallel run garbled the case lines: ${jobs_out}${jobs_err}")
endif()
if(NOT jobs_reason_count EQUAL 1)
    message(FATAL_ERROR "parallel run duplicated the failure output: ${jobs_out}${jobs_err}")
endif()
if(NOT jobs_out MATCHES "1 passed, 1 failed")
    message(FATAL_ERROR "parallel summary is wrong: ${jobs_out}${jobs_err}")
endif()
if(jobs_out MATCHES "hidden output")
    message(FATAL_ERROR "parallel run leaked passing test output: ${jobs_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --jobs 2 --filter fails
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE jobs_filter_out
    ERROR_VARIABLE jobs_filter_err
    RESULT_VARIABLE jobs_filter_code
)
if(jobs_filter_code EQUAL 0)
    message(FATAL_ERROR "parallel filtered run with a failing test passed")
endif()
if(jobs_filter_out MATCHES "app::adds")
    message(FATAL_ERROR "parallel filter did not select the failing case only: ${jobs_filter_out}")
endif()
if(NOT jobs_filter_out MATCHES "0 passed, 1 failed")
    message(FATAL_ERROR "parallel filtered summary is wrong: ${jobs_filter_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --jobs 0
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE jobs_zero_out
    ERROR_VARIABLE jobs_zero_err
    RESULT_VARIABLE jobs_zero_code
)
if(jobs_zero_code EQUAL 0)
    message(FATAL_ERROR "a zero job count was accepted")
endif()
if(NOT jobs_zero_err MATCHES "positive integer")
    message(FATAL_ERROR "a zero job count was not rejected clearly: ${jobs_zero_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --interp
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE interp_out
    ERROR_VARIABLE interp_err
    RESULT_VARIABLE interp_code
)
if(interp_code EQUAL 0)
    message(FATAL_ERROR "interpreter test run did not fail")
endif()
if(NOT interp_out MATCHES "test app::adds \.\.\. ok")
    message(FATAL_ERROR "interpreter run did not report the passing test: ${interp_out}")
endif()
if(NOT interp_out MATCHES "1 passed, 1 failed")
    message(FATAL_ERROR "interpreter summary is wrong: ${interp_out}")
endif()
if(NOT interp_err MATCHES "assertion failed")
    message(FATAL_ERROR "interpreter failure detail is missing: ${interp_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --interp --format=json
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE interp_json_out
    ERROR_VARIABLE interp_json_err
    RESULT_VARIABLE interp_json_code
)
if(interp_json_code EQUAL 0)
    message(FATAL_ERROR "interpreter --format=json run with a failing test passed")
endif()
string(JSON interp_json_count ERROR_VARIABLE interp_json_error LENGTH "${interp_json_out}" cases)
if(interp_json_error)
    message(FATAL_ERROR "interpreter --format=json did not print a JSON run: ${interp_json_error}\n${interp_json_out}${interp_json_err}")
endif()
if(NOT interp_json_count EQUAL 2)
    message(FATAL_ERROR "interpreter --format=json reported ${interp_json_count} cases: ${interp_json_out}")
endif()
test_json_get("${interp_json_out}" interp_first_status cases 0 status)
test_json_get("${interp_json_out}" interp_second_status cases 1 status)
test_json_get("${interp_json_out}" interp_second_exit cases 1 exit_code)
if(NOT interp_first_status STREQUAL "passed" OR NOT interp_second_status STREQUAL "failed" OR
   NOT interp_second_exit EQUAL 134)
    message(FATAL_ERROR "interpreter --format=json statuses are wrong: ${interp_json_out}")
endif()
if(interp_json_out MATCHES "test app::" OR interp_json_out MATCHES "passed, ")
    message(FATAL_ERROR "interpreter JSON mode printed human lines: ${interp_json_out}")
endif()

file(WRITE "${source}" [=[
module app;

test "only one" {
    assert(2 + 2 == 4);
}
]=])

execute_process(
    COMMAND "${MOSAIC}" test
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE passing_out
    ERROR_VARIABLE passing_err
    RESULT_VARIABLE passing_code
)
if(NOT passing_code EQUAL 0)
    message(FATAL_ERROR "a passing package failed (${passing_code}): ${passing_out}${passing_err}")
endif()
if(NOT passing_out MATCHES "test app::only one \\.\\.\\. ok")
    message(FATAL_ERROR "passing test was not reported: ${passing_out}${passing_err}")
endif()
if(NOT passing_out MATCHES "1 test: 1 passed, 0 failed")
    message(FATAL_ERROR "passing summary is wrong: ${passing_out}${passing_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test "${source}"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE explicit_out
    ERROR_VARIABLE explicit_err
    RESULT_VARIABLE explicit_code
)
if(NOT explicit_code EQUAL 0)
    message(FATAL_ERROR "explicit-file test run failed: ${explicit_out}${explicit_err}")
endif()
if(NOT explicit_out MATCHES "only one")
    message(FATAL_ERROR "explicit-file run found no test: ${explicit_out}")
endif()

set(c_project "${WORK_DIR}/cproject")
file(MAKE_DIRECTORY "${c_project}/src")
file(WRITE "${c_project}/mosaic.toml" [=[
[package]
name = "test_c_probe"

[c.native]
headers = ["native.h"]
sources = ["native.c"]
include_dirs = ["."]
]=])
file(WRITE "${c_project}/native.h" "int native_answer(void);\n")
file(WRITE "${c_project}/native.c" "#include \"native.h\"\nint native_answer(void) { return 42; }\n")
file(WRITE "${c_project}/src/main.mos" [=[
module app;

import c "native.h" as native;

test "c call" {
    assert(unsafe { native.native_answer() } == 42);
}
]=])

execute_process(
    COMMAND "${MOSAIC}" test
    WORKING_DIRECTORY "${c_project}"
    OUTPUT_VARIABLE c_out
    ERROR_VARIABLE c_err
    RESULT_VARIABLE c_code
)
if(NOT c_code EQUAL 0)
    message(FATAL_ERROR "C-backed test failed (${c_code}): ${c_out}${c_err}")
endif()
if(NOT c_out MATCHES "test app::c call \.\.\. ok")
    message(FATAL_ERROR "C-backed test was not reported: ${c_out}${c_err}")
endif()

set(crash_project "${WORK_DIR}/crashproject")
file(MAKE_DIRECTORY "${crash_project}/src")
file(WRITE "${crash_project}/mosaic.toml" "[package]\nname = \"test_crash_probe\"\n")
file(WRITE "${crash_project}/src/main.mos" [=[
module app;

import c "stdlib.h" as c;

test "crashes" {
    unsafe { c.abort(); }
}

test "continues" {
    assert(true);
}
]=])

execute_process(
    COMMAND "${MOSAIC}" test
    WORKING_DIRECTORY "${crash_project}"
    OUTPUT_VARIABLE crash_out
    ERROR_VARIABLE crash_err
    RESULT_VARIABLE crash_code
)
if(crash_code EQUAL 0)
    message(FATAL_ERROR "a crashing test did not fail the run")
endif()
if(NOT crash_out MATCHES "test app::crashes \\.\\.\\. FAILED \\(exit 134\\)")
    message(FATAL_ERROR "crash was not reported with its exit code: ${crash_out}${crash_err}")
endif()
if(NOT crash_out MATCHES "test app::continues \\.\\.\\. ok")
    message(FATAL_ERROR "a crash stopped the remaining tests: ${crash_out}${crash_err}")
endif()
if(NOT crash_out MATCHES "1 passed, 1 failed")
    message(FATAL_ERROR "crash summary is wrong: ${crash_out}${crash_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --format=json --filter crashes
    WORKING_DIRECTORY "${crash_project}"
    OUTPUT_VARIABLE crash_json_out
    ERROR_VARIABLE crash_json_err
    RESULT_VARIABLE crash_json_code
)
if(crash_json_code EQUAL 0)
    message(FATAL_ERROR "a crashing test with --format=json passed the run")
endif()
string(JSON crash_json_count ERROR_VARIABLE crash_json_error LENGTH "${crash_json_out}" cases)
if(crash_json_error)
    message(FATAL_ERROR "crash --format=json did not print a JSON run: ${crash_json_error}\n${crash_json_out}${crash_json_err}")
endif()
if(NOT crash_json_count EQUAL 1)
    message(FATAL_ERROR "crash --format=json reported ${crash_json_count} cases: ${crash_json_out}")
endif()
test_json_get("${crash_json_out}" crash_name cases 0 name)
test_json_get("${crash_json_out}" crash_status cases 0 status)
test_json_get("${crash_json_out}" crash_exit cases 0 exit_code)
test_json_get("${crash_json_out}" crash_failed failed)
if(NOT crash_name STREQUAL "crashes" OR NOT crash_status STREQUAL "crashed" OR
   NOT crash_exit EQUAL 134 OR NOT crash_failed EQUAL 1)
    message(FATAL_ERROR "the crash was not reported as crashed: ${crash_json_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --format=xml
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE bad_format_out
    ERROR_VARIABLE bad_format_err
    RESULT_VARIABLE bad_format_code
)
if(bad_format_code EQUAL 0)
    message(FATAL_ERROR "an unknown test format was accepted")
endif()
if(NOT bad_format_err MATCHES "unsupported --format 'xml'" OR
   NOT bad_format_err MATCHES "supported formats: human, json")
    message(FATAL_ERROR "an unknown test format was not rejected clearly: ${bad_format_err}")
endif()
if(NOT bad_format_out STREQUAL "")
    message(FATAL_ERROR "an unknown test format wrote to stdout: ${bad_format_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --filter only
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE filter_out
    ERROR_VARIABLE filter_err
    RESULT_VARIABLE filter_code
)
if(NOT filter_code EQUAL 0)
    message(FATAL_ERROR "filtered test run failed: ${filter_out}${filter_err}")
endif()
if(NOT filter_out MATCHES "1 test: 1 passed, 0 failed")
    message(FATAL_ERROR "filter did not select the test: ${filter_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --interp --filter only
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE interp_filter_out
    ERROR_VARIABLE interp_filter_err
    RESULT_VARIABLE interp_filter_code
)
if(NOT interp_filter_code EQUAL 0)
    message(FATAL_ERROR "interpreter filter failed: ${interp_filter_out}${interp_filter_err}")
endif()
if(NOT interp_filter_out MATCHES "1 test: 1 passed, 0 failed")
    message(FATAL_ERROR "interpreter filter did not select the test: ${interp_filter_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" test --filter no_such_test
    WORKING_DIRECTORY "${project}"
    OUTPUT_VARIABLE empty_out
    ERROR_VARIABLE empty_err
    RESULT_VARIABLE empty_code
)
if(NOT empty_code EQUAL 0)
    message(FATAL_ERROR "empty filter run failed: ${empty_out}${empty_err}")
endif()
if(NOT empty_out MATCHES "no tests found")
    message(FATAL_ERROR "empty filter did not report no tests: ${empty_out}")
endif()
