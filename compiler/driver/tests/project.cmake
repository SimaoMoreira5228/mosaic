cmake_minimum_required(VERSION 3.25)

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")
file(MAKE_DIRECTORY "${WORK_DIR}/vendor/util/src")

file(WRITE "${WORK_DIR}/mosaic.toml" [=[
[package]
name = "demo"
version = "0.1.0"

[dependencies]
util = { path = "vendor/util" }
]=])

file(WRITE "${WORK_DIR}/src/main.mos" [=[
module main;

import util;

fn main() {
    print(util.answer());
}
]=])

file(WRITE "${WORK_DIR}/vendor/util/mosaic.toml" [=[
[package]
name = "util"
sources = ["src"]
]=])

file(WRITE "${WORK_DIR}/vendor/util/src/lib.mos" [=[
module util;

pub fn answer() -> i32 {
    return 42;
}
]=])

execute_process(
    COMMAND "${MOSAIC}" run
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE run_out
    ERROR_VARIABLE run_err
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0)
    message(FATAL_ERROR "project run failed: ${run_err}")
endif()
if(NOT run_out STREQUAL "42\n")
    message(FATAL_ERROR "project run printed '${run_out}', expected '42\\n'")
endif()

execute_process(
    COMMAND "${MOSAIC}" check
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE check_out
    ERROR_VARIABLE check_err
    RESULT_VARIABLE check_code
)
if(NOT check_code EQUAL 0)
    message(FATAL_ERROR "project check failed: ${check_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" tree
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE tree_out
    ERROR_VARIABLE tree_err
    RESULT_VARIABLE tree_code
)
if(NOT tree_code EQUAL 0)
    message(FATAL_ERROR "project tree failed: ${tree_err}")
endif()
if(NOT tree_out MATCHES "util \\(path vendor/util\\)")
    message(FATAL_ERROR "project tree did not show the path dependency: ${tree_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" build
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE build_out
    ERROR_VARIABLE build_err
    RESULT_VARIABLE build_code
)
if(NOT build_code EQUAL 0)
    message(FATAL_ERROR "project build failed: ${build_err}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/build/demo"
    OUTPUT_VARIABLE built_out
    ERROR_VARIABLE built_err
    RESULT_VARIABLE built_code
)
if(NOT built_code EQUAL 0)
    message(FATAL_ERROR "built binary failed: ${built_err}")
endif()
if(NOT built_out STREQUAL "42\n")
    message(FATAL_ERROR "built binary printed '${built_out}', expected '42\\n'")
endif()

find_program(GIT_EXECUTABLE git)
if(NOT GIT_EXECUTABLE)
    message(STATUS "git not found; skipping the git dependency project test")
    return()
endif()

file(MAKE_DIRECTORY "${WORK_DIR}/repo/libs/base/src")
file(MAKE_DIRECTORY "${WORK_DIR}/repo/libs/util/src")
file(WRITE "${WORK_DIR}/repo/libs/base/mosaic.toml" [=[
[package]
name = "base"
]=])
file(WRITE "${WORK_DIR}/repo/libs/base/src/lib.mos" [=[
module base;

pub fn value() -> i32 {
    return 41;
}
]=])
file(WRITE "${WORK_DIR}/repo/libs/util/mosaic.toml" [=[
[package]
name = "util"

[dependencies]
base = { git = "REPO", rev = "PLACEHOLDER", dir = "libs/base" }
]=])
file(READ "${WORK_DIR}/repo/libs/util/mosaic.toml" util_manifest)
string(REPLACE "REPO" "${WORK_DIR}/repo" util_manifest "${util_manifest}")
file(WRITE "${WORK_DIR}/repo/libs/util/mosaic.toml" "${util_manifest}")
file(WRITE "${WORK_DIR}/repo/libs/util/src/lib.mos" [=[
module util;

import base;

pub fn answer() -> i32 {
    return base.value() + 1;
}
]=])

execute_process(
    COMMAND "${GIT_EXECUTABLE}" init --quiet "${WORK_DIR}/repo"
    RESULT_VARIABLE git_code
)
if(NOT git_code EQUAL 0)
    message(FATAL_ERROR "git init failed")
endif()

execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${WORK_DIR}/repo" add -A
    RESULT_VARIABLE git_code
)
if(NOT git_code EQUAL 0)
    message(FATAL_ERROR "git add failed")
endif()

execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${WORK_DIR}/repo"
        -c "user.name=mosaic" -c "user.email=mosaic@example.com" commit -qm base
    RESULT_VARIABLE git_code
)
if(NOT git_code EQUAL 0)
    message(FATAL_ERROR "git commit failed")
endif()

execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${WORK_DIR}/repo" rev-parse HEAD
    OUTPUT_VARIABLE base_commit
    RESULT_VARIABLE git_code
)
if(NOT git_code EQUAL 0)
    message(FATAL_ERROR "git rev-parse failed")
endif()
string(STRIP "${base_commit}" base_commit)

file(READ "${WORK_DIR}/repo/libs/util/mosaic.toml" util_manifest)
string(REPLACE "PLACEHOLDER" "${base_commit}" util_manifest "${util_manifest}")
file(WRITE "${WORK_DIR}/repo/libs/util/mosaic.toml" "${util_manifest}")

execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${WORK_DIR}/repo" add -A
    RESULT_VARIABLE git_code
)
if(NOT git_code EQUAL 0)
    message(FATAL_ERROR "git add failed")
endif()

execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${WORK_DIR}/repo"
        -c "user.name=mosaic" -c "user.email=mosaic@example.com" commit -qm util
    RESULT_VARIABLE git_code
)
if(NOT git_code EQUAL 0)
    message(FATAL_ERROR "git commit failed")
endif()

execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${WORK_DIR}/repo" rev-parse HEAD
    OUTPUT_VARIABLE commit
    RESULT_VARIABLE git_code
)
if(NOT git_code EQUAL 0)
    message(FATAL_ERROR "git rev-parse failed")
endif()
string(STRIP "${commit}" commit)

file(WRITE "${WORK_DIR}/mosaic.toml" [=[
[package]
name = "demo"

[dependencies]
util = { git = "REPO", rev = "COMMIT", dir = "libs/util" }
]=])
file(READ "${WORK_DIR}/mosaic.toml" manifest)
string(REPLACE "REPO" "${WORK_DIR}/repo" manifest "${manifest}")
string(REPLACE "COMMIT" "${commit}" manifest "${manifest}")
file(WRITE "${WORK_DIR}/mosaic.toml" "${manifest}")

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE_DIR=${WORK_DIR}/cache"
        "${MOSAIC}" run
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE git_run_out
    ERROR_VARIABLE git_run_err
    RESULT_VARIABLE git_run_code
)
if(NOT git_run_code EQUAL 0)
    message(FATAL_ERROR "git dependency run failed: ${git_run_err}")
endif()
if(NOT git_run_out STREQUAL "42\n")
    message(FATAL_ERROR "git dependency printed '${git_run_out}', expected '42\\n'")
endif()

file(READ "${WORK_DIR}/mosaic.lock" lock)
if(NOT lock MATCHES "commit = \"${commit}\"")
    message(FATAL_ERROR "lockfile does not pin the commit")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE_DIR=${WORK_DIR}/cache"
        "${MOSAIC}" tree
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE git_tree_out
    ERROR_VARIABLE git_tree_err
    RESULT_VARIABLE git_tree_code
)
if(NOT git_tree_code EQUAL 0)
    message(FATAL_ERROR "git project tree failed: ${git_tree_err}")
endif()
if(NOT git_tree_out MATCHES "util \\(git")
    message(FATAL_ERROR "git project tree did not show the dependency: ${git_tree_out}")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE_DIR=${WORK_DIR}/cache"
        "${MOSAIC}" check
    WORKING_DIRECTORY "${WORK_DIR}"
    ERROR_VARIABLE git_check_err
    RESULT_VARIABLE git_check_code
)
if(NOT git_check_code EQUAL 0)
    message(FATAL_ERROR "cached git dependency failed: ${git_check_err}")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE_DIR=${WORK_DIR}/cache"
        "${MOSAIC}" vendor
    WORKING_DIRECTORY "${WORK_DIR}"
    ERROR_VARIABLE vendor_err
    RESULT_VARIABLE vendor_code
)
if(NOT vendor_code EQUAL 0)
    message(FATAL_ERROR "vendor failed: ${vendor_err}")
endif()

if(NOT EXISTS "${WORK_DIR}/vendor/util/src/lib.mos")
    message(FATAL_ERROR "vendor did not copy the package")
endif()
if(NOT EXISTS "${WORK_DIR}/vendor/base/src/lib.mos")
    message(FATAL_ERROR "vendor did not copy the transitive package")
endif()

file(READ "${WORK_DIR}/mosaic.toml" manifest)
if(NOT manifest MATCHES "path = \"vendor/util\"")
    message(FATAL_ERROR "vendor did not rewrite the manifest")
endif()

file(READ "${WORK_DIR}/vendor/util/mosaic.toml" util_vendored)
if(NOT util_vendored MATCHES "path = \"../base\"")
    message(FATAL_ERROR "vendor did not rewrite the transitive dependency")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE_DIR=${WORK_DIR}/empty-cache"
        "${MOSAIC}" run
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE vendored_out
    ERROR_VARIABLE vendored_err
    RESULT_VARIABLE vendored_code
)
if(NOT vendored_code EQUAL 0)
    message(FATAL_ERROR "vendored project run failed: ${vendored_err}")
endif()
if(NOT vendored_out STREQUAL "42\n")
    message(FATAL_ERROR "vendored project printed '${vendored_out}', expected '42\\n'")
endif()

file(MAKE_DIRECTORY "${WORK_DIR}/conflict/src")
file(MAKE_DIRECTORY "${WORK_DIR}/conflict/vendor/util1/src")
file(MAKE_DIRECTORY "${WORK_DIR}/conflict/vendor/util2/src")
file(MAKE_DIRECTORY "${WORK_DIR}/conflict/vendor/a/src")
file(MAKE_DIRECTORY "${WORK_DIR}/conflict/vendor/b/src")

file(WRITE "${WORK_DIR}/conflict/vendor/util1/mosaic.toml" "[package]\nname = \"util\"\n")
file(WRITE "${WORK_DIR}/conflict/vendor/util1/src/lib.mos" [=[
module util;
pub fn value() -> i32 { return 1; }
]=])
file(WRITE "${WORK_DIR}/conflict/vendor/util2/mosaic.toml" "[package]\nname = \"util\"\n")
file(WRITE "${WORK_DIR}/conflict/vendor/util2/src/lib.mos" [=[
module util;
pub fn value() -> i32 { return 2; }
]=])
file(WRITE "${WORK_DIR}/conflict/vendor/a/mosaic.toml" [=[
[package]
name = "a"

[dependencies]
util = { path = "../util1" }
]=])
file(WRITE "${WORK_DIR}/conflict/vendor/a/src/lib.mos" [=[
module a;
import util;
pub fn value() -> i32 { return util.value(); }
]=])
file(WRITE "${WORK_DIR}/conflict/vendor/b/mosaic.toml" [=[
[package]
name = "b"

[dependencies]
util = { path = "../util2" }
]=])
file(WRITE "${WORK_DIR}/conflict/vendor/b/src/lib.mos" [=[
module b;
import util;
pub fn value() -> i32 { return util.value(); }
]=])
file(WRITE "${WORK_DIR}/conflict/mosaic.toml" [=[
[package]
name = "conflict"

[dependencies]
a = { path = "vendor/a" }
b = { path = "vendor/b" }
]=])
file(WRITE "${WORK_DIR}/conflict/src/main.mos" [=[
module main;
import a;
import b;
fn main() { print(a.value()); print(b.value()); }
]=])

execute_process(
    COMMAND "${MOSAIC}" check
    WORKING_DIRECTORY "${WORK_DIR}/conflict"
    OUTPUT_VARIABLE conflict_out
    ERROR_VARIABLE conflict_err
    RESULT_VARIABLE conflict_code
)
if(conflict_code EQUAL 0)
    message(FATAL_ERROR "conflicting package sources should fail")
endif()
if(NOT conflict_err MATCHES "different sources")
    message(FATAL_ERROR "conflict diagnostic missing: ${conflict_err}")
endif()

file(READ "${WORK_DIR}/conflict/mosaic.toml" conflict_manifest)
string(APPEND conflict_manifest "\n[patch]\nutil = { path = \"vendor/util1\" }\n")
file(WRITE "${WORK_DIR}/conflict/mosaic.toml" "${conflict_manifest}")

execute_process(
    COMMAND "${MOSAIC}" run
    WORKING_DIRECTORY "${WORK_DIR}/conflict"
    OUTPUT_VARIABLE patched_out
    ERROR_VARIABLE patched_err
    RESULT_VARIABLE patched_code
)
if(NOT patched_code EQUAL 0)
    message(FATAL_ERROR "patched project failed: ${patched_err}")
endif()
if(NOT patched_out STREQUAL "1\n1\n")
    message(FATAL_ERROR "patched project printed '${patched_out}', expected '1\\n1\\n'")
endif()

file(MAKE_DIRECTORY "${WORK_DIR}/pathproj/src")
file(MAKE_DIRECTORY "${WORK_DIR}/pathproj/libs")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${WORK_DIR}/repo/libs/util" "${WORK_DIR}/pathproj/libs/util"
    RESULT_VARIABLE copy_code
)
if(NOT copy_code EQUAL 0)
    message(FATAL_ERROR "could not copy the path dependency")
endif()

file(WRITE "${WORK_DIR}/pathproj/mosaic.toml" [=[
[package]
name = "pathproj"

[dependencies]
util = { path = "libs/util" }
]=])
file(WRITE "${WORK_DIR}/pathproj/src/main.mos" [=[
module main;
import util;
fn main() { print(util.answer()); }
]=])

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE_DIR=${WORK_DIR}/cache"
        "${MOSAIC}" vendor
    WORKING_DIRECTORY "${WORK_DIR}/pathproj"
    ERROR_VARIABLE path_vendor_err
    RESULT_VARIABLE path_vendor_code
)
if(NOT path_vendor_code EQUAL 0)
    message(FATAL_ERROR "vendor of a path dependency failed: ${path_vendor_err}")
endif()

if(NOT EXISTS "${WORK_DIR}/pathproj/vendor/base/src/lib.mos")
    message(FATAL_ERROR "vendor did not copy the git dependency of a path package")
endif()

file(READ "${WORK_DIR}/pathproj/libs/util/mosaic.toml" path_util)
if(NOT path_util MATCHES "path = \"../../vendor/base\"")
    message(FATAL_ERROR "vendor did not rewrite the path dependency manifest: ${path_util}")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE_DIR=${WORK_DIR}/path-empty"
        "${MOSAIC}" run
    WORKING_DIRECTORY "${WORK_DIR}/pathproj"
    OUTPUT_VARIABLE path_out
    ERROR_VARIABLE path_err
    RESULT_VARIABLE path_code
)
if(NOT path_code EQUAL 0)
    message(FATAL_ERROR "vendored path project failed offline: ${path_err}")
endif()
if(NOT path_out STREQUAL "42\n")
    message(FATAL_ERROR "vendored path project printed '${path_out}', expected '42\\n'")
endif()

execute_process(
    COMMAND "${MOSAIC}" tree
    WORKING_DIRECTORY "${WORK_DIR}/conflict"
    OUTPUT_VARIABLE patched_tree
    ERROR_VARIABLE patched_tree_err
    RESULT_VARIABLE patched_tree_code
)
if(NOT patched_tree_code EQUAL 0)
    message(FATAL_ERROR "patched tree failed: ${patched_tree_err}")
endif()
if(NOT patched_tree MATCHES "util \\(path vendor/util1\\) \\[patched\\]")
    message(FATAL_ERROR "tree did not show the patch override: ${patched_tree}")
endif()

file(MAKE_DIRECTORY "${WORK_DIR}/cconfig/include")
file(MAKE_DIRECTORY "${WORK_DIR}/cconfig/src")
file(WRITE "${WORK_DIR}/cconfig/include/config.h" [=[
#ifndef CONFIG_H
#define CONFIG_H
#define DEMO_VALUE DEMO_FLAG
#endif
]=])
file(WRITE "${WORK_DIR}/cconfig/mosaic.toml" [=[
[package]
name = "cconfig"

[c.demo]
headers = ["config.h"]
include_dirs = ["include"]
defines = ["DEMO_FLAG=7"]
standard = "gnu11"

[c.math]
headers = ["math.h"]
standard = "gnu11"
]=])
file(WRITE "${WORK_DIR}/cconfig/src/main.mos" [=[
module main;
import c "config.h" as demo;
import c "math.h" as math;
fn main() {
    print(demo.DEMO_VALUE);
    print(math.M_PI > 3.0);
}
]=])

execute_process(
    COMMAND "${MOSAIC}" run
    WORKING_DIRECTORY "${WORK_DIR}/cconfig"
    OUTPUT_VARIABLE cconfig_out
    ERROR_VARIABLE cconfig_err
    RESULT_VARIABLE cconfig_code
)
if(NOT cconfig_code EQUAL 0)
    message(FATAL_ERROR "c import config run failed: ${cconfig_err}")
endif()
if(NOT cconfig_out STREQUAL "7\ntrue\n")
    message(FATAL_ERROR "c import config printed '${cconfig_out}'")
endif()

execute_process(
    COMMAND "${MOSAIC}" run --via-c
    WORKING_DIRECTORY "${WORK_DIR}/cconfig"
    OUTPUT_VARIABLE cconfig_c_out
    ERROR_VARIABLE cconfig_c_err
    RESULT_VARIABLE cconfig_c_code
)
if(NOT cconfig_c_code EQUAL 0)
    message(FATAL_ERROR "c import config via-c run failed: ${cconfig_c_err}")
endif()
if(NOT cconfig_c_out STREQUAL "7\ntrue\n")
    message(FATAL_ERROR "c import config via-c printed '${cconfig_c_out}'")
endif()


file(MAKE_DIRECTORY "${WORK_DIR}/csources/include")
file(MAKE_DIRECTORY "${WORK_DIR}/csources/src")
file(WRITE "${WORK_DIR}/csources/include/demo.h" [=[
#ifndef DEMO_H
#define DEMO_H
int demo_answer(void);
#endif
]=])
file(WRITE "${WORK_DIR}/csources/src/demo.c" [=[
#include "demo.h"

int demo_answer(void) {
    return DEMO_FLAG + 41;
}
]=])
file(WRITE "${WORK_DIR}/csources/mosaic.toml" [=[
[package]
name = "csources"

[c.demo]
headers = ["include/demo.h"]
sources = ["src/demo.c"]
include_dirs = ["include"]
defines = ["DEMO_FLAG=1"]
standard = "c11"
]=])
file(WRITE "${WORK_DIR}/csources/src/main.mos" [=[
module main;
import c "demo.h" as demo;
fn main() { print(unsafe { demo.demo_answer() }); }
]=])

execute_process(
    COMMAND "${MOSAIC}" run --via-c
    WORKING_DIRECTORY "${WORK_DIR}/csources"
    OUTPUT_VARIABLE csources_out
    ERROR_VARIABLE csources_err
    RESULT_VARIABLE csources_code
)
if(NOT csources_code EQUAL 0)
    message(FATAL_ERROR "C source build failed: ${csources_err}")
endif()
if(NOT csources_out STREQUAL "42\n")
    message(FATAL_ERROR "C source build printed '${csources_out}'")
endif()

execute_process(
    COMMAND "${MOSAIC}" build -o timed_demo --timings
    WORKING_DIRECTORY "${WORK_DIR}/csources"
    OUTPUT_VARIABLE ctiming_out
    ERROR_VARIABLE ctiming_err
    RESULT_VARIABLE ctiming_code
)
if(NOT ctiming_code EQUAL 0)
    message(FATAL_ERROR "timed build failed: ${ctiming_err}")
endif()
if(NOT ctiming_err MATCHES "link:")
    message(FATAL_ERROR "timed build did not report link time: ${ctiming_err}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/csources/timed_demo"
    OUTPUT_VARIABLE ctiming_program_out
    ERROR_VARIABLE ctiming_program_err
    RESULT_VARIABLE ctiming_program_code
)
if(NOT ctiming_program_code EQUAL 0 OR NOT ctiming_program_out STREQUAL "42\n")
    message(FATAL_ERROR "timed build output was '${ctiming_program_out}': ${ctiming_program_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-import compdb -o compile_commands.json
    WORKING_DIRECTORY "${WORK_DIR}/csources"
    ERROR_VARIABLE compdb_err
    RESULT_VARIABLE compdb_code
)
if(NOT compdb_code EQUAL 0)
    message(FATAL_ERROR "compdb failed: ${compdb_err}")
endif()

file(READ "${WORK_DIR}/csources/compile_commands.json" compdb_json)
if(NOT compdb_json MATCHES "src/demo.c")
    message(FATAL_ERROR "compdb did not list the C source: ${compdb_json}")
endif()
if(NOT compdb_json MATCHES "DEMO_FLAG=1")
    message(FATAL_ERROR "compdb did not list the define: ${compdb_json}")
endif()

file(MAKE_DIRECTORY "${WORK_DIR}/cconflict/include")
file(MAKE_DIRECTORY "${WORK_DIR}/cconflict/src")
file(WRITE "${WORK_DIR}/cconflict/include/a.h" [=[
#define CONFLICT_VALUE 1
]=])
file(WRITE "${WORK_DIR}/cconflict/mosaic.toml" [=[
[package]
name = "cconflict"

[c.one]
headers = ["a.h"]
include_dirs = ["include"]
defines = ["CONFLICT_VALUE=1"]

[c.two]
headers = ["a.h"]
include_dirs = ["include"]
defines = ["CONFLICT_VALUE=2"]
]=])
file(WRITE "${WORK_DIR}/cconflict/src/main.mos" [=[
module main;
import c "a.h" as one;
import c "a.h" as two;
fn main() { print(one.CONFLICT_VALUE); print(two.CONFLICT_VALUE); }
]=])

execute_process(
    COMMAND "${MOSAIC}" check
    WORKING_DIRECTORY "${WORK_DIR}/cconflict"
    OUTPUT_VARIABLE cconflict_out
    ERROR_VARIABLE cconflict_err
    RESULT_VARIABLE cconflict_code
)
if(cconflict_code EQUAL 0)
    message(FATAL_ERROR "the same header imported with two C configurations should fail")
endif()
if(NOT cconflict_err MATCHES "more than one C configuration")
    message(FATAL_ERROR "C configuration conflict diagnostic missing: ${cconflict_err}")
endif()

file(MAKE_DIRECTORY "${WORK_DIR}/cdep/dep/include")
file(MAKE_DIRECTORY "${WORK_DIR}/cdep/dep/src")
file(MAKE_DIRECTORY "${WORK_DIR}/cdep/app/src")
file(WRITE "${WORK_DIR}/cdep/dep/include/dep.h" [=[
#ifndef DEP_H
#define DEP_H
int dep_answer(void);
#endif
]=])
file(WRITE "${WORK_DIR}/cdep/dep/src/dep.c" [=[
#include "dep.h"
int dep_answer(void) {
    return 9;
}
]=])
file(WRITE "${WORK_DIR}/cdep/dep/mosaic.toml" [=[
[package]
name = "dep"

[c.native]
headers = ["include/dep.h"]
sources = ["src/dep.c"]
include_dirs = ["include"]
]=])
file(WRITE "${WORK_DIR}/cdep/dep/src/lib.mos" [=[
module dep;
import c "dep.h" as native;
pub fn answer() -> c_int {
    return unsafe { native.dep_answer() };
}
]=])
file(WRITE "${WORK_DIR}/cdep/app/mosaic.toml" [=[
[package]
name = "app"

[dependencies]
dep = { path = "../dep" }
]=])
file(WRITE "${WORK_DIR}/cdep/app/src/main.mos" [=[
module main;
import dep;
fn main() { print(dep.answer()); }
]=])

execute_process(
    COMMAND "${MOSAIC}" run --via-c
    WORKING_DIRECTORY "${WORK_DIR}/cdep/app"
    OUTPUT_VARIABLE cdep_out
    ERROR_VARIABLE cdep_err
    RESULT_VARIABLE cdep_code
)
if(NOT cdep_code EQUAL 0)
    message(FATAL_ERROR "dependency C configuration failed: ${cdep_err}")
endif()
if(NOT cdep_out STREQUAL "9\n")
    message(FATAL_ERROR "dependency C configuration printed '${cdep_out}'")
endif()

file(MAKE_DIRECTORY "${WORK_DIR}/monorepo/libs/base/src")
file(MAKE_DIRECTORY "${WORK_DIR}/monorepo/libs/util/src")
file(WRITE "${WORK_DIR}/monorepo/libs/base/mosaic.toml" "[package]\nname = \"base\"\n")
file(WRITE "${WORK_DIR}/monorepo/libs/base/src/lib.mos" [=[
module base;
pub fn value() -> i32 { return 20; }
]=])
file(WRITE "${WORK_DIR}/monorepo/libs/util/mosaic.toml" [=[
[package]
name = "util"

[dependencies]
base = { path = "../base" }
]=])
file(WRITE "${WORK_DIR}/monorepo/libs/util/src/lib.mos" [=[
module util;
import base;
pub fn answer() -> i32 { return base.value() + 1; }
]=])

execute_process(
    COMMAND "${GIT_EXECUTABLE}" init --quiet "${WORK_DIR}/monorepo"
    RESULT_VARIABLE mono_code
)
if(NOT mono_code EQUAL 0)
    message(FATAL_ERROR "monorepo git init failed")
endif()
execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${WORK_DIR}/monorepo" add -A
    RESULT_VARIABLE mono_code
)
if(NOT mono_code EQUAL 0)
    message(FATAL_ERROR "monorepo git add failed")
endif()
execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${WORK_DIR}/monorepo"
        -c "user.name=mosaic" -c "user.email=mosaic@example.com" commit -qm monorepo
    RESULT_VARIABLE mono_code
)
if(NOT mono_code EQUAL 0)
    message(FATAL_ERROR "monorepo git commit failed")
endif()
execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${WORK_DIR}/monorepo" rev-parse HEAD
    OUTPUT_VARIABLE mono_commit
    RESULT_VARIABLE mono_code
)
if(NOT mono_code EQUAL 0)
    message(FATAL_ERROR "monorepo git rev-parse failed")
endif()
string(STRIP "${mono_commit}" mono_commit)

file(MAKE_DIRECTORY "${WORK_DIR}/monoproj/src")
file(WRITE "${WORK_DIR}/monoproj/mosaic.toml" [=[
[package]
name = "monoproj"

[dependencies]
util = { git = "REPO", rev = "COMMIT", dir = "libs/util" }
]=])
file(READ "${WORK_DIR}/monoproj/mosaic.toml" mono_manifest)
string(REPLACE "REPO" "${WORK_DIR}/monorepo" mono_manifest "${mono_manifest}")
string(REPLACE "COMMIT" "${mono_commit}" mono_manifest "${mono_manifest}")
file(WRITE "${WORK_DIR}/monoproj/mosaic.toml" "${mono_manifest}")
file(WRITE "${WORK_DIR}/monoproj/src/main.mos" [=[
module main;
import util;
fn main() { print(util.answer()); }
]=])

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE_DIR=${WORK_DIR}/mono-cache"
        "${MOSAIC}" run
    WORKING_DIRECTORY "${WORK_DIR}/monoproj"
    OUTPUT_VARIABLE mono_run_out
    ERROR_VARIABLE mono_run_err
    RESULT_VARIABLE mono_run_code
)
if(NOT mono_run_code EQUAL 0)
    message(FATAL_ERROR "monorepo git path dependency run failed: ${mono_run_err}")
endif()
if(NOT mono_run_out STREQUAL "21\n")
    message(FATAL_ERROR "monorepo git path dependency printed '${mono_run_out}'")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE_DIR=${WORK_DIR}/mono-cache"
        "${MOSAIC}" vendor
    WORKING_DIRECTORY "${WORK_DIR}/monoproj"
    OUTPUT_VARIABLE mono_vendor_out
    ERROR_VARIABLE mono_vendor_err
    RESULT_VARIABLE mono_vendor_code
)
if(NOT mono_vendor_code EQUAL 0)
    message(FATAL_ERROR "monorepo vendor failed: ${mono_vendor_err}")
endif()
if(NOT EXISTS "${WORK_DIR}/monoproj/vendor/base/src/lib.mos")
    message(FATAL_ERROR "monorepo vendor did not copy sibling path dependency")
endif()
