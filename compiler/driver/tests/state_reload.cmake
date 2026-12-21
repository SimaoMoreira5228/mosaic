cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC CC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "state_reload.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/project/src")

set(project "${WORK_DIR}/project")
set(source "${project}/src/main.mos")
file(WRITE "${project}/mosaic.toml" "[package]\nname = \"state_probe\"\n")

set(v1_source [=[
@reloadable
module hot;

@repr(C)
@state
pub struct Counter {
    value: i64;
}

@export("step")
pub fn step(state: &mut Counter) -> i64 {
    state.value += 1;
    return state.value;
}
]=])

file(WRITE "${source}" "${v1_source}")

function(build_library name)
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E env "MOSAIC_CACHE=${WORK_DIR}/cache"
            "${MOSAIC}" build --shared --cc "${CC}" -o "${WORK_DIR}/${name}.so"
        WORKING_DIRECTORY "${project}"
        OUTPUT_VARIABLE build_out
        ERROR_VARIABLE build_err
        RESULT_VARIABLE build_code
    )
    if(NOT build_code EQUAL 0)
        message(FATAL_ERROR "building ${name} failed (${build_code}): ${build_err}${build_out}")
    endif()
endfunction()

build_library("libv1")

set(host_source [=[
#include <dlfcn.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint64_t (*size_fn)(void);
typedef const char* (*type_fn)(void);
typedef const char* (*hash_fn)(void);
typedef void (*init_fn)(void*);
typedef int64_t (*step_fn)(int64_t*);

struct library {
    void* handle;
    size_fn size;
    type_fn type;
    hash_fn hash;
    init_fn init;
    step_fn step;
};

static int symbol(void* handle, const char* name, void* target, size_t size) {
    void* found = dlsym(handle, name);
    if (found == NULL) {
        fprintf(stderr, "missing symbol %s: %s\n", name, dlerror());
        return 0;
    }
    memcpy(target, &found, size);
    return 1;
}

static int open_library(const char* path, struct library* lib) {
    memset(lib, 0, sizeof *lib);
    lib->handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (lib->handle == NULL) {
        fprintf(stderr, "cannot open %s: %s\n", path, dlerror());
        return 0;
    }
    if (!symbol(lib->handle, "mosaic_state_size", &lib->size, sizeof lib->size) ||
        !symbol(lib->handle, "mosaic_state_type", &lib->type, sizeof lib->type) ||
        !symbol(lib->handle, "mosaic_state_hash", &lib->hash, sizeof lib->hash) ||
        !symbol(lib->handle, "mosaic_state_init", &lib->init, sizeof lib->init) ||
        !symbol(lib->handle, "step", &lib->step, sizeof lib->step)) {
        dlclose(lib->handle);
        lib->handle = NULL;
        return 0;
    }
    return 1;
}

static void print_step(const struct library* lib, void* state) {
    printf("%" PRId64 "\n", (int64_t)lib->step(state));
}

static int layout_matches(const struct library* lib, size_t allocated, const char* hash) {
    if ((size_t)lib->size() == allocated && strcmp(lib->hash(), hash) == 0) {
        return 1;
    }
    printf("restart: type %s changed layout\n", lib->type());
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: %s <mode> <library> [new-library]\n", argv[0]);
        return 2;
    }

    struct library first;
    if (!open_library(argv[2], &first)) {
        return 2;
    }

    const size_t allocated = (size_t)first.size();
    if (allocated == 0) {
        fprintf(stderr, "mosaic_state_size returned zero\n");
        return 2;
    }

    void* state = calloc(allocated, 1);
    if (state == NULL) {
        fprintf(stderr, "calloc failed\n");
        return 2;
    }
    first.init(state);

    if (strcmp(argv[1], "v1") == 0) {
        print_step(&first, state);
        print_step(&first, state);
        dlclose(first.handle);
        free(state);
        return 0;
    }

    if (argc < 4) {
        fprintf(stderr, "mode %s needs a second library\n", argv[1]);
        return 2;
    }

    char hash[128];
    snprintf(hash, sizeof hash, "%s", first.hash());

    print_step(&first, state);
    print_step(&first, state);
    dlclose(first.handle);

    struct library second;
    if (!open_library(argv[3], &second)) {
        free(state);
        return 2;
    }

    if (!layout_matches(&second, allocated, hash)) {
        dlclose(second.handle);
        free(state);
        return 3;
    }

    if (strcmp(argv[1], "v2") != 0) {
        fprintf(stderr, "error: a layout change was not reported\n");
        dlclose(second.handle);
        free(state);
        return 4;
    }

    print_step(&second, state);
    dlclose(second.handle);
    free(state);
    return 0;
}
]=])

file(WRITE "${WORK_DIR}/host.c" "${host_source}")

execute_process(
    COMMAND "${CC}" -std=c11 -Wall -Wextra -Werror -pedantic
        "${WORK_DIR}/host.c" -o "${WORK_DIR}/host" -ldl
    OUTPUT_VARIABLE host_cc_out
    ERROR_VARIABLE host_cc_err
    RESULT_VARIABLE host_cc_code
)
if(NOT host_cc_code EQUAL 0)
    message(FATAL_ERROR "the reload host did not compile: ${host_cc_err}${host_cc_out}")
endif()

function(run_host mode old_library new_library out_code out_text)
    execute_process(
        COMMAND "${WORK_DIR}/host" "${mode}" "${WORK_DIR}/${old_library}.so"
            "${WORK_DIR}/${new_library}.so"
        OUTPUT_VARIABLE run_out
        ERROR_VARIABLE run_err
        RESULT_VARIABLE run_code
    )
    set(${out_code} "${run_code}" PARENT_SCOPE)
    set(${out_text} "${run_out}${run_err}" PARENT_SCOPE)
endfunction()

run_host("v1" "libv1" "libv1" v1_code v1_text)
if(NOT v1_code EQUAL 0 OR NOT v1_text STREQUAL "1\n2\n")
    message(FATAL_ERROR "v1 host printed '${v1_text}' (${v1_code}), expected '1\\n2\\n'")
endif()

set(v2_source [=[
@reloadable
module hot;

@repr(C)
@state
pub struct Counter {
    value: i64;
}

@export("step")
pub fn step(state: &mut Counter) -> i64 {
    state.value += 2;
    return state.value;
}
]=])
file(WRITE "${source}" "${v2_source}")
build_library("libv2")

run_host("v2" "libv1" "libv2" v2_code v2_text)
if(NOT v2_code EQUAL 0 OR NOT v2_text STREQUAL "1\n2\n4\n")
    message(FATAL_ERROR "v2 host printed '${v2_text}' (${v2_code}), expected '1\\n2\\n4\\n'")
endif()

set(v3_source [=[
@reloadable
module hot;

@repr(C)
@state
pub struct Counter {
    value: i32;
}

@export("step")
pub fn step(state: &mut Counter) -> i64 {
    state.value += 2;
    return state.value as i64;
}
]=])
file(WRITE "${source}" "${v3_source}")
build_library("libv3")

run_host("v3" "libv1" "libv3" v3_code v3_text)
if(v3_code EQUAL 0)
    message(FATAL_ERROR "v3 accepted storage with a changed layout: ${v3_text}")
endif()
string(FIND "${v3_text}" "restart: type Counter changed layout" restart_at)

set(v4_source [=[
@reloadable
module hot;

@repr(C)
@state
pub struct Counter {
    count: i64;
}

@export("step")
pub fn step(state: &mut Counter) -> i64 {
    state.count += 2;
    return state.count;
}
]=])
file(WRITE "${source}" "${v4_source}")
build_library("libv4")

run_host("v4" "libv1" "libv4" v4_code v4_text)
if(v4_code EQUAL 0)
    message(FATAL_ERROR "v4 accepted storage with the same size but a different layout: ${v4_text}")
endif()
string(FIND "${v4_text}" "restart: type Counter changed layout" v4_restart_at)
if(v4_restart_at EQUAL -1)
    message(FATAL_ERROR "v4 did not name the changed type: ${v4_text}")
endif()

if(restart_at EQUAL -1)
    message(FATAL_ERROR "v3 did not report the layout change: ${v3_text}")
endif()
