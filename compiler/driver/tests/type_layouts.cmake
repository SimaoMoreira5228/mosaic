foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "type_layouts.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")

file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"type_layout_probe\"\n")
file(WRITE "${WORK_DIR}/src/main.mos" [=[
@reloadable
module shapes;

pub struct Point {
    x: i32;
    y: i32;
}

pub enum Shape {
    Circle(i32),
    Rect(i32),
}

fn main() {
    print(size_of<Point>());
}
]=])

execute_process(
    COMMAND "${MOSAIC}" emit-c -o "${WORK_DIR}/first.c"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE first_out
    ERROR_VARIABLE first_err
    RESULT_VARIABLE first_code
)
if(NOT first_code EQUAL 0)
    message(FATAL_ERROR "first emit failed (${first_code}): ${first_err}${first_out}")
endif()

file(READ "${WORK_DIR}/first.c" first_c)
if(NOT first_c MATCHES "\\{\"shapes\", \"Point\", \"([0-9a-f]+)\", \"1\"\\}")
    message(FATAL_ERROR "Point layout entry is missing or not marked reloadable")
endif()
set(point_hash "${CMAKE_MATCH_1}")

if(NOT first_c MATCHES "\\{\"shapes\", \"Shape\", \"([0-9a-f]+)\", \"1\"\\}")
    message(FATAL_ERROR "Shape layout entry is missing or not marked reloadable")
endif()
set(shape_hash "${CMAKE_MATCH_1}")

file(WRITE "${WORK_DIR}/src/main.mos" [=[
@reloadable
module shapes;

pub struct Point {
    x: i64;
    y: i32;
}

pub enum Shape {
    Circle(i32),
    Rect(i32),
}

fn main() {
    print(size_of<Point>());
}
]=])

execute_process(
    COMMAND "${MOSAIC}" emit-c -o "${WORK_DIR}/second.c"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE second_out
    ERROR_VARIABLE second_err
    RESULT_VARIABLE second_code
)
if(NOT second_code EQUAL 0)
    message(FATAL_ERROR "second emit failed (${second_code}): ${second_err}${second_out}")
endif()

file(READ "${WORK_DIR}/second.c" second_c)
if(NOT second_c MATCHES "\\{\"shapes\", \"Point\", \"([0-9a-f]+)\", \"1\"\\}")
    message(FATAL_ERROR "Point layout entry is missing after the field change")
endif()
set(changed_point_hash "${CMAKE_MATCH_1}")

if(changed_point_hash STREQUAL point_hash)
    message(FATAL_ERROR "Point layout hash did not change after a field type change")
endif()

if(NOT second_c MATCHES "\\{\"shapes\", \"Shape\", \"([0-9a-f]+)\", \"1\"\\}")
    message(FATAL_ERROR "Shape layout entry is missing after the field change")
endif()
if(NOT CMAKE_MATCH_1 STREQUAL shape_hash)
    message(FATAL_ERROR "Shape layout hash changed even though Shape did not")
endif()
