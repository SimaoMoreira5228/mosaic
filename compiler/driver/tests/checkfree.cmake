cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "checkfree.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/safe.mos" [=[
module safe;

@checkfree
fn safe() -> i32 {
    return 1;
}

fn main() {
    print(safe());
}
]=])

execute_process(
    COMMAND "${MOSAIC}" check "${WORK_DIR}/safe.mos"
    OUTPUT_VARIABLE safe_out
    ERROR_VARIABLE safe_err
    RESULT_VARIABLE safe_code
)
if(NOT safe_code EQUAL 0)
    message(FATAL_ERROR "a check-free function without checks failed: ${safe_err}")
endif()

file(WRITE "${WORK_DIR}/constant.mos" [=[
module constant;

const I: usize = 1;

@checkfree
fn first(xs: i32[3]) -> i32 {
    return xs[1];
}

@checkfree
fn middle(xs: i32[3]) -> i32 {
    return xs[I];
}

@checkfree
fn literal() -> i32 {
    return [10, 20, 30][1];
}

fn main() {
    print(first([10, 20, 30]));
    print(middle([10, 20, 30]));
    print(literal());
}
]=])

execute_process(
    COMMAND "${MOSAIC}" check --bce-report "${WORK_DIR}/constant.mos"
    OUTPUT_VARIABLE constant_out
    ERROR_VARIABLE constant_err
    RESULT_VARIABLE constant_code
)
if(NOT constant_code EQUAL 0)
    message(FATAL_ERROR "constant array indices were not check-free: ${constant_err}")
endif()
if(constant_out MATCHES "bounds check")
    message(FATAL_ERROR "--bce-report listed a constant array index: ${constant_out}")
endif()

file(WRITE "${WORK_DIR}/range.mos" [=[
module range;

fn f(xs: i32[3]) -> i32 {
    return xs[4];
}

fn main() {
    print(f([10, 20, 30]));
}
]=])

execute_process(
    COMMAND "${MOSAIC}" run "${WORK_DIR}/range.mos"
    OUTPUT_VARIABLE range_out
    ERROR_VARIABLE range_err
    RESULT_VARIABLE range_code
)
if(range_code EQUAL 0)
    message(FATAL_ERROR "an out-of-range constant index was accepted")
endif()
if(NOT range_err MATCHES "E-TYPE-INDEX-RANGE")
    message(FATAL_ERROR "missing E-TYPE-INDEX-RANGE: ${range_err}")
endif()
if(range_err MATCHES "trap\\[bounds_check\\]")
    message(FATAL_ERROR "an out-of-range constant index fell back to a runtime trap: ${range_err}")
endif()

file(WRITE "${WORK_DIR}/bad.mos" [=[
module bad;

@checkfree
fn bad(xs: slice<i32>) -> i32 {
    return xs[0];
}

fn main() {
    print(bad([1, 2, 3][:]));
}
]=])

execute_process(
    COMMAND "${MOSAIC}" check "${WORK_DIR}/bad.mos"
    OUTPUT_VARIABLE bad_out
    ERROR_VARIABLE bad_err
    RESULT_VARIABLE bad_code
)
if(bad_code EQUAL 0)
    message(FATAL_ERROR "a check-free function with a bounds check was accepted")
endif()
if(NOT bad_err MATCHES "E-CHECKFREE")
    message(FATAL_ERROR "missing E-CHECKFREE: ${bad_err}")
endif()
if(NOT bad_err MATCHES "still contains a bounds check")
    message(FATAL_ERROR "wrong check-free message: ${bad_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" check --bce-report "${WORK_DIR}/bad.mos"
    OUTPUT_VARIABLE report_out
    ERROR_VARIABLE report_err
    RESULT_VARIABLE report_code
)
if(report_code EQUAL 0)
    message(FATAL_ERROR "the report run did not fail on E-CHECKFREE")
endif()
if(NOT report_out MATCHES "bounds check in bad")
    message(FATAL_ERROR "--bce-report did not list the check: ${report_out}")
endif()
if(NOT report_out MATCHES "bad.mos:[0-9]+:[0-9]+")
    message(FATAL_ERROR "--bce-report did not include a source location: ${report_out}")
endif()
