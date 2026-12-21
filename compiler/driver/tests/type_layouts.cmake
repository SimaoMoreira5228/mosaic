cmake_minimum_required(VERSION 3.25)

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
    COMMAND ${CMAKE_COMMAND} -E env "MOSAIC_CACHE=${WORK_DIR}/cache"
        "${MOSAIC}" emit-c -o "${WORK_DIR}/first.c"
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
    COMMAND ${CMAKE_COMMAND} -E env "MOSAIC_CACHE=${WORK_DIR}/cache"
        "${MOSAIC}" emit-c -o "${WORK_DIR}/second.c"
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

execute_process(
    COMMAND ${CMAKE_COMMAND} -E env "MOSAIC_CACHE=${WORK_DIR}/cache"
        "${MOSAIC}" emit-c --split "${WORK_DIR}/split"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE split_out
    ERROR_VARIABLE split_err
    RESULT_VARIABLE split_code
)
if(NOT split_code EQUAL 0)
    message(FATAL_ERROR "split emit failed (${split_code}): ${split_err}${split_out}")
endif()

file(READ "${WORK_DIR}/split/shared.c" split_shared)
if(NOT split_shared MATCHES "\\{\"shapes\", \"Point\", \"${changed_point_hash}\", \"1\"\\}")
    message(FATAL_ERROR "split shared.c does not carry the Point layout hash")
endif()

set(cache_dir "${WORK_DIR}/build_cache")
function(cached_build name)
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E env "MOSAIC_CACHE=${cache_dir}"
            "${MOSAIC}" build -o "${WORK_DIR}/${name}"
        WORKING_DIRECTORY "${WORK_DIR}"
        OUTPUT_VARIABLE build_out
        ERROR_VARIABLE build_err
        RESULT_VARIABLE build_code
    )
    if(NOT build_code EQUAL 0)
        message(FATAL_ERROR "cached build '${name}' failed: ${build_err}${build_out}")
    endif()
endfunction()

function(cache_count out)
    file(GLOB entries "${cache_dir}/gen-c/*/*.c")
    list(LENGTH entries count)
    set(${out} "${count}" PARENT_SCOPE)
endfunction()

cached_build("layout_first")
cache_count(first_count)
if(first_count EQUAL 0)
    message(FATAL_ERROR "the layout build did not fill the generated-C cache")
endif()

cached_build("layout_second")
cache_count(second_count)
if(NOT second_count EQUAL first_count)
    message(FATAL_ERROR "a no-change build added a cache entry (${second_count} vs ${first_count})")
endif()

file(WRITE "${WORK_DIR}/src/main.mos" [=[
@reloadable
module shapes;

pub struct Point {
    x: i64;
    y: i64;
}

pub enum Shape {
    Circle(i32),
    Rect(i32),
}

fn main() {
    print(size_of<Point>());
}
]=])

cached_build("layout_third")
cache_count(third_count)
if(NOT third_count GREATER first_count)
    message(FATAL_ERROR "a layout change reused the generated-C cache entry")
endif()
