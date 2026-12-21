cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "meta_cache.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
set(project "${WORK_DIR}/project")
set(cache_dir "${WORK_DIR}/cache")
file(MAKE_DIRECTORY "${project}/src")

file(WRITE "${project}/mosaic.toml" "[package]\nname = \"meta_cache_probe\"\n")
file(WRITE "${project}/src/gen.mos" [=[
module gen;

import std.meta;

pub interface Summary {
    fn summary(&self) -> string_view;
}

pub generator produce(target: meta.StructInfo) {
    let method = meta.method("summary");
    method.receiver_shared_self();
    method.returns(meta.type_of<string_view>());
    let body = meta.block();
    meta.append(body, meta.return_value(meta.string_value("v1")));
    method.body(body);
    meta.emit_impl(target.ty, meta.type_of<Summary>(), method);
}
]=])
file(WRITE "${project}/src/model.mos" [=[
module model;

import gen;

@gen.produce
pub struct Thing {
    pub value: i32;
}

pub fn describe(value: &Thing) -> string_view {
    return value.summary();
}
]=])
file(WRITE "${project}/src/main.mos" [=[
module main;

import model;

fn main() {
    let thing = model.Thing { value: 1 };
    print(model.describe(&thing));
}
]=])

function(run_build label out_var err_var code_var)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE=${cache_dir}"
            "${MOSAIC}" build --timings -o "${WORK_DIR}/${label}"
        WORKING_DIRECTORY "${project}"
        OUTPUT_VARIABLE build_out
        ERROR_VARIABLE build_err
        RESULT_VARIABLE build_code
    )
    set(${out_var} "${build_out}" PARENT_SCOPE)
    set(${err_var} "${build_err}" PARENT_SCOPE)
    set(${code_var} "${build_code}" PARENT_SCOPE)
endfunction()

function(run_binary label expected)
    execute_process(
        COMMAND "${WORK_DIR}/${label}"
        OUTPUT_VARIABLE run_out
        RESULT_VARIABLE run_code
    )
    if(NOT run_code EQUAL 0 OR NOT run_out STREQUAL "${expected}\n")
        message(FATAL_ERROR "${label} printed '${run_out}' (${run_code}), expected '${expected}\\n'")
    endif()
endfunction()

function(model_summary out_var)
    file(GLOB summaries "${cache_dir}/summaries/*/*.sum")
    foreach(candidate IN LISTS summaries)
        file(STRINGS "${candidate}" header LIMIT_COUNT 12)
        string(JOIN "\n" text ${header})
        if(text MATCHES "(^|\n)module 5:model(\n|$)")
            file(READ "${candidate}" contents)
            set(${out_var} "${contents}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
    message(FATAL_ERROR "could not find the model module summary")
endfunction()

run_build(first first_out first_err first_code)
if(NOT first_code EQUAL 0)
    message(FATAL_ERROR "first meta build failed: ${first_err}${first_out}")
endif()
run_binary(first "v1")

model_summary(first_summary)
if(NOT first_summary MATCHES "meta-dependencies 1")
    message(FATAL_ERROR "model summary did not record its meta dependency")
endif()
if(NOT first_summary MATCHES "interface-hash ([0-9a-f]+)")
    message(FATAL_ERROR "model summary has no interface hash")
endif()
set(first_interface "${CMAKE_MATCH_1}")
if(NOT first_summary MATCHES "meta 64:([0-9a-f]+)")
    message(FATAL_ERROR "model summary has no hashed meta dependency")
endif()
set(first_dependency "${CMAKE_MATCH_1}")

file(READ "${project}/src/gen.mos" generator_source)
string(REPLACE "string_value(\"v1\")" "string_value(\"v2\")" generator_source "${generator_source}")
file(WRITE "${project}/src/gen.mos" "${generator_source}")

run_build(second second_out second_err second_code)
if(NOT second_code EQUAL 0)
    message(FATAL_ERROR "second meta build failed: ${second_err}${second_out}")
endif()
run_binary(second "v2")

model_summary(second_summary)
if(NOT second_summary MATCHES "interface-hash ([0-9a-f]+)")
    message(FATAL_ERROR "second model summary has no interface hash")
endif()
set(second_interface "${CMAKE_MATCH_1}")
if(first_interface STREQUAL second_interface)
    message(FATAL_ERROR "generator source edit did not change the dependent module interface hash")
endif()
if(NOT second_summary MATCHES "meta 64:([0-9a-f]+)")
    message(FATAL_ERROR "second model summary has no hashed meta dependency")
endif()
set(second_dependency "${CMAKE_MATCH_1}")
if(first_dependency STREQUAL second_dependency)
    message(FATAL_ERROR "generator source edit did not change the recorded meta dependency")
endif()
