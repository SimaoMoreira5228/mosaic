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
    assert(native.native_answer() == 42);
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
