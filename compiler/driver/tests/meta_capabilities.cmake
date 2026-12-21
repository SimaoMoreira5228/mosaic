cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "meta_capabilities.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")
file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"meta_capabilities\"\n")

file(WRITE "${WORK_DIR}/src/model.mos" [=[
module model;

import std.meta;

pub struct Secret {
    hidden: i32;
    pub shown: i32;
}

pub struct FieldGranted {
    @meta.grant_inspect
    hidden: i32;
    pub shown: i32;
}

@meta.grant_inspect
pub struct WholeGranted {
    hidden: i32;
    pub shown: i32;
}
]=])

file(WRITE "${WORK_DIR}/src/main.mos" [=[
module main;

import model;
import std.meta;

pub interface Summary {
    fn summary(&self) -> string_view;
}

pub generator summarize(target: meta.StructInfo) {
    var text = "secret:";
    for field in meta.type_of<model.Secret>().fields {
        text = text + " " + field.name;
    }
    text = text + " field_granted:";
    for field in meta.type_of<model.FieldGranted>().fields {
        text = text + " " + field.name;
    }
    text = text + " whole_granted:";
    for field in meta.type_of<model.WholeGranted>().fields {
        text = text + " " + field.name;
    }

    let method = meta.method("summary");
    method.receiver_shared_self();
    method.returns(meta.type_of<string_view>());
    let body = meta.block();
    meta.append(body, meta.return_value(meta.string_value(text)));
    method.body(body);
    meta.emit_impl(target.ty, meta.type_of<Summary>(), method);
}

@summarize
struct Marker {
    value: i32;
}

fn main() {
    let marker = Marker { value: 1 };
    print(marker.summary());
}
]=])

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env MOSAIC_CACHE=off "${MOSAIC}" run
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE run_out
    ERROR_VARIABLE run_err
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0)
    message(FATAL_ERROR "meta capabilities run failed: ${run_err}${run_out}")
endif()
set(expected_out "secret: shown field_granted: hidden shown whole_granted: hidden shown\n")
if(NOT run_out STREQUAL expected_out)
    message(FATAL_ERROR "meta capabilities output differs: ${run_out}")
endif()
