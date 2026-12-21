cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC CC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "export_abi.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")

file(WRITE "${WORK_DIR}/src/lib.mos" [=[
module main;

@export("mosaic_add")
pub fn add(a: i32, b: i32) -> i32 {
    return a + b;
}

@export("mosaic_sum")
pub fn sum(values: slice<i32>) -> i64 {
    var total: i64 = 0;
    for value in values {
        total = total + (value as i64);
    }
    return total;
}

@export("mosaic_text_len")
pub fn text_len(text: string_view) -> usize {
    return text.len();
}

@export("mosaic_bytes_len")
pub fn bytes_len(data: byte_view) -> usize {
    return data.len();
}

@export("mosaic_bytes_first")
pub fn bytes_first(data: byte_view) -> u8 {
    return data[0];
}

@export("mosaic_bytes_all")
pub fn bytes_all(data: byte_view) -> byte_view {
    return data;
}

@export("mosaic_greet")
pub fn greet(name: c_string_view) -> c_string_view {
    return name;
}

@export("mosaic_deref_or")
pub fn deref_or(value: Option<&i32>, fallback: i32) -> i32 {
    match value {
        Some(inner) => { return *inner; }
        None => { return fallback; }
    }
}

@export("mosaic_pick")
pub fn pick(value: Option<&i32>) -> Option<&i32> {
    return value;
}

pub enum Mode {
    Off,
    Slow,
    Fast,
}

@export("mosaic_mode_next")
pub fn mode_next(mode: Mode) -> Mode {
    match mode {
        Mode.Off => { return Mode.Slow; }
        Mode.Slow => { return Mode.Fast; }
        Mode.Fast => { return Mode.Off; }
    }
}

@export("mosaic_is_fast")
pub fn is_fast(mode: Mode) -> bool {
    match mode {
        Mode.Fast => { return true; }
        _ => { return false; }
    }
}

@repr(u8)
pub enum Tiny {
    Zero,
    One,
    Two,
}

@export("mosaic_tiny_next")
pub fn tiny_next(value: Tiny) -> Tiny {
    match value {
        Tiny.Zero => { return Tiny.One; }
        Tiny.One => { return Tiny.Two; }
        Tiny.Two => { return Tiny.Zero; }
    }
}

@repr(i16)
pub enum Signed {
    Empty,
    Value(i32),
}

@export("mosaic_signed_inc")
pub fn signed_inc(value: Signed) -> Signed {
    match value {
        Signed.Empty => { return Signed.Empty; }
        Signed.Value(inner) => { return Signed.Value(inner + 1); }
    }
}

@export("mosaic_identity_raw")
pub fn identity_raw(pointer: raw<void>) -> raw<void> {
    return pointer;
}

@repr(C)
pub struct Point {
    x: i32;
    y: i32;
}

@repr(C)
pub struct Pair {
    first: Point;
    values: i32[2];
    tag: u8;
}

@export("mosaic_point_add")
pub fn point_add(a: Point, b: Point) -> Point {
    return Point { x: a.x + b.x, y: a.y + b.y };
}

@export("mosaic_pair_sum")
pub fn pair_sum(pair: Pair) -> i32 {
    return pair.first.x + pair.first.y + pair.values[0] + pair.values[1] + (pair.tag as i32);
}

@export("mosaic_option_inc")
pub fn option_inc(value: Option<i32>) -> Option<i32> {
    match value {
        Some(inner) => { return Some(inner + 1); }
        None => { return None; }
    }
}

@export("mosaic_result_map")
pub fn result_map(value: Result<i32, i32>) -> Result<i32, i32> {
    match value {
        Ok(inner) => { return Ok(inner + 1); }
        Err(code) => { return Err(code - 1); }
    }
}

pub enum Shape {
    Dot,
    Circle(i32),
    Rect(i32, i32),
}

@export("mosaic_shape_area")
pub fn shape_area(shape: Shape) -> i32 {
    return match shape {
        Shape.Dot => 0,
        Shape.Circle(radius) => 3 * radius * radius,
        Shape.Rect(width, height) => width * height,
    };
}

@export("mosaic_shape_grow")
pub fn shape_grow(shape: Shape, by: i32) -> Shape {
    return match shape {
        Shape.Dot => Shape.Dot,
        Shape.Circle(radius) => Shape.Circle(radius + by),
        Shape.Rect(width, height) => Shape.Rect(width + by, height + by),
    };
}

@export("mosaic_shape_ptr")
pub fn shape_ptr(shape: raw<Shape>) -> raw<Shape> {
    return shape;
}

distinct type ItemId = i32;

@export("mosaic_item_id")
pub fn item_id(value: ItemId) -> ItemId {
    return value;
}
]=])

execute_process(
    COMMAND "${MOSAIC}" emit-c --library "${WORK_DIR}/src/lib.mos" -o "${WORK_DIR}/lib.c"
    RESULT_VARIABLE emit_c_code
    ERROR_VARIABLE emit_c_err
)
if(NOT emit_c_code EQUAL 0)
    message(FATAL_ERROR "emit-c --library failed: ${emit_c_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" emit-header "${WORK_DIR}/src/lib.mos" -o "${WORK_DIR}/lib.h"
    RESULT_VARIABLE emit_h_code
    ERROR_VARIABLE emit_h_err
)
if(NOT emit_h_code EQUAL 0)
    message(FATAL_ERROR "emit-header failed: ${emit_h_err}")
endif()

file(READ "${WORK_DIR}/lib.h" header)
foreach(needle
    "int32_t mosaic_add(int32_t, int32_t);"
    "int64_t mosaic_sum(mosaic_slice_int32_t);"
    "uint64_t mosaic_text_len(mosaic_string_view);"
    "typedef struct mosaic_byte_view {"
    "uint64_t mosaic_bytes_len(mosaic_byte_view);"
    "uint8_t mosaic_bytes_first(mosaic_byte_view);"
    "mosaic_byte_view mosaic_bytes_all(mosaic_byte_view);"
    "static_assert(offsetof(mosaic_byte_view, ptr) == 0,"
    "static_assert(offsetof(mosaic_byte_view, len) == sizeof(void*),"
    "static_assert(sizeof(mosaic_byte_view) == sizeof(void*) + sizeof(size_t),"
    "const char* mosaic_greet(const char*);"
    "int32_t mosaic_deref_or(int32_t*, int32_t);"
    "int32_t* mosaic_pick(int32_t*);"
    "int32_t mosaic_mode_next(int32_t);"
    "uint8_t mosaic_is_fast(int32_t);"
    "uint8_t mosaic_tiny_next(uint8_t);"
    "typedef struct mosaic_enum_Signed {"
    "int16_t tag;"
    "mosaic_enum_Signed mosaic_signed_inc(mosaic_enum_Signed);"
    "static_assert(sizeof(((mosaic_enum_Signed*)0)->tag) == sizeof(int16_t),"
    "void* mosaic_identity_raw(void*);"
    "typedef struct mosaic_Point mosaic_Point;"
    "mosaic_Point mosaic_point_add(mosaic_Point, mosaic_Point);"
    "typedef struct mosaic_Pair mosaic_Pair;"
    "struct mosaic_Pair {"
    "int32_t values[2];"
    "int32_t mosaic_pair_sum(mosaic_Pair);"
    "typedef struct mosaic_option_int32_t"
    "mosaic_option_int32_t mosaic_option_inc(mosaic_option_int32_t);"
    "typedef struct mosaic_result_int32_t_int32_t"
    "mosaic_result_int32_t_int32_t mosaic_result_map(mosaic_result_int32_t_int32_t);"
    "typedef struct mosaic_enum_Shape {"
    "int32_t tag;"
    "} v2;"
    "mosaic_enum_Shape mosaic_shape_grow(mosaic_enum_Shape, int32_t);"
    "mosaic_enum_Shape* mosaic_shape_ptr(mosaic_enum_Shape*);"
    "int32_t mosaic_item_id(int32_t);"
    "static_assert(offsetof(mosaic_enum_Shape, u.v1) >= sizeof(int32_t),"
    "static_assert(sizeof(mosaic_string_view) == sizeof(void*) + sizeof(size_t),"
)
    string(FIND "${header}" "${needle}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "emit-header output lacks `${needle}`:\n${header}")
    endif()
endforeach()

file(WRITE "${WORK_DIR}/consumer.c" [=[
#include <stdio.h>

#include "lib.h"

int main(void) {
    if (mosaic_add(2, 3) != 5) {
        return 1;
    }

    int32_t values[] = {1, 2, 3, 4};
    mosaic_slice_int32_t slice = {values, 4};
    if (mosaic_sum(slice) != 10) {
        return 2;
    }

    const char* text = "hello";
    mosaic_string_view view = {(const uint8_t*)text, 5};
    if (mosaic_text_len(view) != 5) {
        return 3;
    }

    const uint8_t raw[] = {0x68, 0x69, 0x00, 0xC3};
    mosaic_byte_view bytes = {raw, 4};
    if (mosaic_bytes_len(bytes) != 4) {
        return 35;
    }
    if (mosaic_bytes_first(bytes) != 0x68) {
        return 36;
    }
    mosaic_byte_view bytes_out = mosaic_bytes_all(bytes);
    if (bytes_out.ptr != raw || bytes_out.len != 4) {
        return 37;
    }
    if (mosaic_greet(text) != text) {
        return 4;
    }

    if (mosaic_item_id(9) != 9) {
        return 5;
    }

    int32_t value = 7;
    if (mosaic_deref_or(&value, 0) != 7) {
        return 5;
    }
    if (mosaic_deref_or(NULL, 9) != 9) {
        return 6;
    }
    if (mosaic_pick(&value) != &value) {
        return 7;
    }
    if (mosaic_pick(NULL) != NULL) {
        return 8;
    }

    if (mosaic_mode_next(0) != 1) {
        return 9;
    }
    if (mosaic_mode_next(1) != 2) {
        return 10;
    }
    if (mosaic_mode_next(2) != 0) {
        return 11;
    }
    if (mosaic_is_fast(0) != 0) {
        return 12;
    }
    if (mosaic_is_fast(2) != 1) {
        return 13;
    }

    if (mosaic_tiny_next(0) != 1) {
        return 30;
    }
    if (mosaic_tiny_next(1) != 2) {
        return 31;
    }
    if (mosaic_tiny_next(2) != 0) {
        return 32;
    }

    mosaic_enum_Signed signed_empty;
    signed_empty.tag = 0;
    mosaic_enum_Signed signed_out = mosaic_signed_inc(signed_empty);
    if (signed_out.tag != 0) {
        return 33;
    }
    mosaic_enum_Signed signed_value;
    signed_value.tag = 1;
    signed_value.u.v1.f0 = 41;
    signed_out = mosaic_signed_inc(signed_value);
    if (signed_out.tag != 1 || signed_out.u.v1.f0 != 42) {
        return 34;
    }

    int32_t marker = 0;
    if (mosaic_identity_raw(&marker) != &marker) {
        return 14;
    }
    if (mosaic_identity_raw(NULL) != NULL) {
        return 15;
    }

    mosaic_Point a = {1, 2};
    mosaic_Point b = {10, 20};
    mosaic_Point sum = mosaic_point_add(a, b);
    if (sum.x != 11 || sum.y != 22) {
        return 16;
    }

    mosaic_Pair pair = {{3, 4}, {5, 6}, 7};
    if (mosaic_pair_sum(pair) != 25) {
        return 17;
    }

    mosaic_option_int32_t some;
    some.tag = 0;
    some.value = 5;
    mosaic_option_int32_t option_out = mosaic_option_inc(some);
    if (option_out.tag != 0 || option_out.value != 6) {
        return 18;
    }

    mosaic_option_int32_t none;
    none.tag = 1;
    none.value = 0;
    option_out = mosaic_option_inc(none);
    if (option_out.tag != 1) {
        return 19;
    }

    mosaic_result_int32_t_int32_t ok;
    ok.tag = 0;
    ok.ok = 10;
    mosaic_result_int32_t_int32_t result_out = mosaic_result_map(ok);
    if (result_out.tag != 0 || result_out.ok != 11) {
        return 20;
    }

    mosaic_result_int32_t_int32_t err;
    err.tag = 1;
    err.err = 7;
    result_out = mosaic_result_map(err);
    if (result_out.tag != 1 || result_out.err != 6) {
        return 21;
    }

    mosaic_enum_Shape dot;
    dot.tag = 0;
    if (mosaic_shape_area(dot) != 0) {
        return 22;
    }

    mosaic_enum_Shape circle;
    circle.tag = 1;
    circle.u.v1.f0 = 2;
    if (mosaic_shape_area(circle) != 12) {
        return 23;
    }

    mosaic_enum_Shape rect;
    rect.tag = 2;
    rect.u.v2.f0 = 3;
    rect.u.v2.f1 = 4;
    if (mosaic_shape_area(rect) != 12) {
        return 24;
    }

    mosaic_enum_Shape grown = mosaic_shape_grow(circle, 3);
    if (grown.tag != 1 || grown.u.v1.f0 != 5) {
        return 25;
    }
    grown = mosaic_shape_grow(rect, 2);
    if (grown.tag != 2 || grown.u.v2.f0 != 5 || grown.u.v2.f1 != 6) {
        return 26;
    }
    if (mosaic_shape_area(grown) != 30) {
        return 27;
    }

    mosaic_enum_Shape* same = mosaic_shape_ptr(&grown);
    if (same != &grown) {
        return 28;
    }
    if (mosaic_shape_ptr(NULL) != NULL) {
        return 29;
    }

    printf("ok\n");
    return 0;
}
]=])

execute_process(
    COMMAND "${CC}" -std=c11 -Wall -Wextra -Werror -pedantic
        "${WORK_DIR}/lib.c" "${WORK_DIR}/consumer.c" -o "${WORK_DIR}/consumer"
    RESULT_VARIABLE cc_code
    ERROR_VARIABLE cc_err
)
if(NOT cc_code EQUAL 0)
    message(FATAL_ERROR "the C consumer did not compile: ${cc_err}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/consumer"
    OUTPUT_VARIABLE run_out
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0)
    message(FATAL_ERROR "the C consumer exited with ${run_code}")
endif()
if(NOT run_out STREQUAL "ok\n")
    message(FATAL_ERROR "the C consumer printed '${run_out}', expected 'ok\\n'")
endif()
