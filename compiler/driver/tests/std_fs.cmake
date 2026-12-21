cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR CC_LIST)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "std_fs.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"std_fs\"\n")
file(WRITE "${WORK_DIR}/program.mos" [=[
module std_fs_test;

import std.core.result;
import std.env;
import std.fs;
import std.process;
import std.testing;

fn path_of(name: c_string_view) -> c_string_view {
    return env.get(name).unwrap();
}

fn open_file(path: c_string_view) -> fs.File {
    return match fs.File.open(path) {
        Ok(file) => file,
        Err(_) => unreachable(),
    };
}

fn create_file(path: c_string_view) -> fs.File {
    return match fs.File.create(path) {
        Ok(file) => file,
        Err(_) => unreachable(),
    };
}

fn temporary_file() -> fs.File {
    return match fs.File.temporary() {
        Ok(file) => file,
        Err(_) => unreachable(),
    };
}

fn open_fails(path: c_string_view) -> bool {
    return match fs.File.open(path) {
        Ok(file) => {
            file.abandon();
            return false;
        }
        Err(_) => true,
    };
}

fn main() {
    let first = path_of(c"MOSAIC_STD_FS_FIRST");
    let second = path_of(c"MOSAIC_STD_FS_SECOND");

    var created = create_file(first);
    let data = [104u8, 101, 108, 108, 111];
    testing.expect_eq(created.write(data[:]).unwrap(), 5);
    created.close().unwrap();

    var opened = open_file(first);
    var buffer: u8[8] = [0, 0, 0, 0, 0, 0, 0, 0];
    let sink = &mut buffer;
    testing.expect_eq(opened.read(sink[:]).unwrap(), 5);
    testing.expect_eq(buffer[0], 104);
    testing.expect_eq(buffer[4], 111);
    opened.close().unwrap();

    fs.rename(first, second).unwrap();
    testing.expect(open_fails(first));
    var moved = open_file(second);
    moved.close().unwrap();
    fs.remove(second).unwrap();
    testing.expect(open_fails(second));

    var scratch = temporary_file();
    let digits = [65u8, 66, 67];
    testing.expect_eq(scratch.write(digits[:]).unwrap(), 3);
    testing.expect_eq(scratch.tell().unwrap(), 3);
    scratch.seek_start(0).unwrap();
    var tail: u8[4] = [0, 0, 0, 0];
    let tail_sink = &mut tail;
    testing.expect_eq(scratch.read(tail_sink[:]).unwrap(), 3);
    testing.expect_eq(tail[2], 67);
    scratch.close().unwrap();

    testing.expect(process.run(c"exit 0").is_ok());
    testing.expect(process.run(c"exit 1").is_err());
    print("ok");
}
]=])

string(REPLACE "," ";" compilers "${CC_LIST}")
foreach(compiler IN LISTS compilers)
    foreach(optimization IN ITEMS -O0 -O2)
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env MOSAIC_CACHE=off
                "MOSAIC_STD_FS_FIRST=${WORK_DIR}/first.tmp"
                "MOSAIC_STD_FS_SECOND=${WORK_DIR}/second.tmp"
                "${MOSAIC}" run --via-c --cc "${compiler}" --cflag "${optimization}" program.mos
            WORKING_DIRECTORY "${WORK_DIR}"
            OUTPUT_VARIABLE actual_out
            ERROR_VARIABLE actual_err
            RESULT_VARIABLE actual_code
        )
        if(NOT actual_code EQUAL 0)
            message(FATAL_ERROR "${compiler} ${optimization} run failed: ${actual_err}")
        endif()
        if(NOT actual_out STREQUAL "ok\n")
            message(FATAL_ERROR "${compiler} ${optimization} output differs\n--- actual\n${actual_out}")
        endif()
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env MOSAIC_CACHE=off
                "MOSAIC_STD_FS_FIRST=${WORK_DIR}/first.tmp"
                "MOSAIC_STD_FS_SECOND=${WORK_DIR}/second.tmp"
                "${MOSAIC}" run program.mos
            WORKING_DIRECTORY "${WORK_DIR}"
            OUTPUT_VARIABLE interp_out
            ERROR_VARIABLE interp_err
            RESULT_VARIABLE interp_code
        )
        if(NOT interp_code EQUAL 0)
            message(FATAL_ERROR "interpreter run failed: ${interp_err}")
        endif()
        if(NOT interp_out STREQUAL "ok\n")
            message(FATAL_ERROR "interpreter output differs\n--- actual\n${interp_out}")
        endif()
    endforeach()
endforeach()
