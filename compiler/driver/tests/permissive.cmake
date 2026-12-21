cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "permissive.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/legacy.mos" [=[
module legacy;

@permissive;

pub fn read(pointer: raw<u8>) -> u8 {
    return unsafe { *pointer };
}

pub fn unchecked(pointer: raw<u8>) -> u8 {
    return *pointer;
}
]=])

file(WRITE "${WORK_DIR}/app.mos" [=[
module app;

import legacy;

fn main() {
    let pointer: raw<u8> = null;
    print(legacy.read(pointer));
    print(*pointer);
}
]=])

execute_process(
    COMMAND "${MOSAIC}" check "${WORK_DIR}/legacy.mos"
    OUTPUT_VARIABLE legacy_out
    ERROR_VARIABLE legacy_err
    RESULT_VARIABLE legacy_code
)
if(NOT legacy_code EQUAL 0)
    message(FATAL_ERROR "the permissive module failed: ${legacy_err}")
endif()

file(WRITE "${WORK_DIR}/owned.mos" [=[
module owned;

@permissive;

struct Buffer {
    size: usize;

    pub static fn allocate(n: usize) -> Buffer;
    pub fn read(&self) -> usize;
}

fn consume(buffer: Buffer);

fn use_after_move() {
    var a = Buffer.allocate(64);
    var b = move(a);
    a.read();
}

fn main() {}
]=])

execute_process(
    COMMAND "${MOSAIC}" check "${WORK_DIR}/owned.mos"
    OUTPUT_VARIABLE owned_out
    ERROR_VARIABLE owned_err
    RESULT_VARIABLE owned_code
)
if(owned_code EQUAL 0)
    message(FATAL_ERROR "a permissive module accepted a use after move")
endif()
if(NOT owned_err MATCHES "E-MOVE-USE")
    message(FATAL_ERROR "the permissive module did not report E-MOVE-USE: ${owned_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" check "${WORK_DIR}/legacy.mos" "${WORK_DIR}/app.mos"
    OUTPUT_VARIABLE check_out
    ERROR_VARIABLE check_err
    RESULT_VARIABLE check_code
)
if(check_code EQUAL 0)
    message(FATAL_ERROR "the strict module accepted a raw dereference")
endif()
if(NOT check_err MATCHES "E-TYPE-UNSAFE")
    message(FATAL_ERROR "missing E-TYPE-UNSAFE: ${check_err}")
endif()
if(NOT check_err MATCHES "app\\.mos")
    message(FATAL_ERROR "the strict-module error did not name app.mos: ${check_err}")
endif()
if(check_err MATCHES "legacy\\.mos")
    message(FATAL_ERROR "the permissive module reported a raw-operation error: ${check_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" check --trust-report "${WORK_DIR}/legacy.mos" "${WORK_DIR}/app.mos"
    OUTPUT_VARIABLE report_out
    ERROR_VARIABLE report_err
    RESULT_VARIABLE report_code
)
if(report_code EQUAL 0)
    message(FATAL_ERROR "the trust report run accepted a strict raw dereference")
endif()

string(FIND "${report_out}" "module app [strict] unsafe-blocks=0" app_at)
string(FIND "${report_out}" "module legacy [permissive] unsafe-blocks=1\n  raw-deref count=2 in read x1, unchecked x1\n" legacy_at)
if(app_at EQUAL -1)
    message(FATAL_ERROR "the trust report did not classify app as strict: ${report_out}")
endif()
if(legacy_at EQUAL -1)
    message(FATAL_ERROR "the trust report did not classify legacy as permissive: ${report_out}")
endif()
if(app_at GREATER legacy_at)
    message(FATAL_ERROR "the trust report is not in module order: ${report_out}")
endif()
