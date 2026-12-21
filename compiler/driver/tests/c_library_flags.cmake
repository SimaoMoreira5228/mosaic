cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR CC)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "c_library_flags.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")

file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"cflags_demo\"\n\n[c.native]\nheaders = [\"native.h\"]\nsources = [\"native.c\"]\ninclude_dirs = [\".\"]\ncflags = [\"-DNATIVE_VALUE=42\"]\nlink_flags = [\"-Wl,--no-undefined\"]\n")
file(WRITE "${WORK_DIR}/native.h" "int native_value(void);\n")
file(WRITE "${WORK_DIR}/native.c" "#include \"native.h\"\nint native_value(void) { return NATIVE_VALUE; }\n")
file(WRITE "${WORK_DIR}/src/main.mos" "module main;\nimport c \"native.h\" as native;\nfn main() { print(unsafe { native.native_value() }); }\n")

execute_process(
    COMMAND "${MOSAIC}" build -o "${WORK_DIR}/demo" --cc "${CC}"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE build_out
    ERROR_VARIABLE build_err
    RESULT_VARIABLE build_code
)
if(NOT build_code EQUAL 0)
    message(FATAL_ERROR "build with cflags failed (${build_code}): ${build_err}${build_out}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/demo"
    OUTPUT_VARIABLE run_out
    ERROR_VARIABLE run_err
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0 OR NOT run_out STREQUAL "42\n")
    message(FATAL_ERROR "cflags program printed '${run_out}': ${run_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-import compdb -o "${WORK_DIR}/compile_commands.json"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE compdb_out
    ERROR_VARIABLE compdb_err
    RESULT_VARIABLE compdb_code
)
if(NOT compdb_code EQUAL 0)
    message(FATAL_ERROR "compdb failed (${compdb_code}): ${compdb_err}${compdb_out}")
endif()

file(READ "${WORK_DIR}/compile_commands.json" compdb)
if(NOT compdb MATCHES "-DNATIVE_VALUE=42")
    message(FATAL_ERROR "compdb is missing the cflags entry: ${compdb}")
endif()

file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"cflags_demo\"\n\n[c.native]\nheaders = [\"native.h\"]\nsources = [\"native.c\"]\ninclude_dirs = [\".\"]\ncflags = [\"-DNATIVE_VALUE=42\"]\nlink_flags = [\"-Wl,--mosaic-bogus-flag\"]\n")

execute_process(
    COMMAND "${MOSAIC}" build -o "${WORK_DIR}/bad" --cc "${CC}"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE bad_out
    ERROR_VARIABLE bad_err
    RESULT_VARIABLE bad_code
)
if(bad_code EQUAL 0)
    message(FATAL_ERROR "a bogus link flag was accepted")
endif()
if(NOT bad_err MATCHES "mosaic-bogus-flag")
    message(FATAL_ERROR "the linker did not see the link flag: ${bad_err}${bad_out}")
endif()

file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"header_only\"\n\n[c.native]\nheaders = [\"native.h\"]\ninclude_dirs = [\".\"]\nlink_flags = [\"-Wl,--no-undefined\"]\n")
file(WRITE "${WORK_DIR}/src/main.mos" "module main;\nimport c \"native.h\" as native;\nfn main() { print(7); }\n")

execute_process(
    COMMAND "${MOSAIC}" build -o "${WORK_DIR}/header_only" --cc "${CC}"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE header_out
    ERROR_VARIABLE header_err
    RESULT_VARIABLE header_code
)
if(NOT header_code EQUAL 0)
    message(FATAL_ERROR "header-only link flags failed (${header_code}): ${header_err}${header_out}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/header_only"
    OUTPUT_VARIABLE header_run
    ERROR_VARIABLE header_run_err
    RESULT_VARIABLE header_run_code
)
if(NOT header_run_code EQUAL 0 OR NOT header_run STREQUAL "7\n")
    message(FATAL_ERROR "header-only program printed '${header_run}': ${header_run_err}")
endif()

file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"header_only\"\n\n[c.native]\nheaders = [\"native.h\"]\ninclude_dirs = [\".\"]\nlink_flags = [\"-Wl,--mosaic-header-only-flag\"]\n")

execute_process(
    COMMAND "${MOSAIC}" build -o "${WORK_DIR}/header_bad" --cc "${CC}"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE header_bad_out
    ERROR_VARIABLE header_bad_err
    RESULT_VARIABLE header_bad_code
)
if(header_bad_code EQUAL 0)
    message(FATAL_ERROR "a header-only bogus link flag was accepted")
endif()
if(NOT header_bad_err MATCHES "mosaic-header-only-flag")
    message(FATAL_ERROR "the header-only linker did not see the link flag: ${header_bad_err}${header_bad_out}")
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"header_only\"\n\n[c.native]\nheaders = [\"native.h\"]\ninclude_dirs = [\".\"]\nlink_flags_linux = [\"-Wl,--mosaic-linux-only-flag\"]\n")

    execute_process(
        COMMAND "${MOSAIC}" build -o "${WORK_DIR}/linux_bad" --cc "${CC}"
        WORKING_DIRECTORY "${WORK_DIR}"
        OUTPUT_VARIABLE linux_bad_out
        ERROR_VARIABLE linux_bad_err
        RESULT_VARIABLE linux_bad_code
    )
    if(linux_bad_code EQUAL 0)
        message(FATAL_ERROR "a target-specific bogus link flag was accepted")
    endif()
    if(NOT linux_bad_err MATCHES "mosaic-linux-only-flag")
        message(FATAL_ERROR "the linker did not see the target link flag: ${linux_bad_err}${linux_bad_out}")
    endif()
endif()
