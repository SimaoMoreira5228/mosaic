cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "profile.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")

set(manifest "${WORK_DIR}/mosaic.toml")
set(source "${WORK_DIR}/src/main.mos")

file(WRITE "${manifest}" "[package]\nname = \"profile_probe\"\nprofile = \"core\"\n")
file(WRITE "${source}" "module main;\nimport std.io;\nfn main() { io.println(1); }\n")

execute_process(
    COMMAND "${MOSAIC}" check
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE core_out
    ERROR_VARIABLE core_err
    RESULT_VARIABLE core_code
)
if(core_code EQUAL 0)
    message(FATAL_ERROR "a core package imported std.io")
endif()
if(NOT core_err MATCHES "E-BUILD-PROFILE")
    message(FATAL_ERROR "the profile error is missing: ${core_err}")
endif()
if(NOT core_err MATCHES "std.io")
    message(FATAL_ERROR "the profile error did not name the import: ${core_err}")
endif()

foreach(threaded_module IN ITEMS "std.thread" "std.sync.channel")
    file(WRITE "${source}" "module main;\nimport ${threaded_module};\nfn main() {}\n")
    execute_process(
        COMMAND "${MOSAIC}" check
        WORKING_DIRECTORY "${WORK_DIR}"
        OUTPUT_VARIABLE threaded_out
        ERROR_VARIABLE threaded_err
        RESULT_VARIABLE threaded_code
    )
    if(threaded_code EQUAL 0)
        message(FATAL_ERROR "a core package imported ${threaded_module}")
    endif()
    if(NOT threaded_err MATCHES "E-BUILD-PROFILE")
        message(FATAL_ERROR "the core profile error for ${threaded_module} is missing: ${threaded_err}")
    endif()
    if(NOT threaded_err MATCHES "${threaded_module}")
        message(FATAL_ERROR "the profile error did not name ${threaded_module}: ${threaded_err}")
    endif()
endforeach()

file(WRITE "${manifest}" "[package]\nname = \"profile_probe\"\nprofile = \"std\"\n")

execute_process(
    COMMAND "${MOSAIC}" check
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE std_out
    ERROR_VARIABLE std_err
    RESULT_VARIABLE std_code
)
if(NOT std_code EQUAL 0)
    message(FATAL_ERROR "a std package failed: ${std_err}${std_out}")
endif()

file(WRITE "${manifest}" "[package]\nname = \"profile_probe\"\nprofile = \"fast\"\n")

execute_process(
    COMMAND "${MOSAIC}" check
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE bad_out
    ERROR_VARIABLE bad_err
    RESULT_VARIABLE bad_code
)
if(bad_code EQUAL 0)
    message(FATAL_ERROR "an invalid profile was accepted")
endif()
if(NOT bad_err MATCHES "profile.*core.*alloc.*std")
    message(FATAL_ERROR "the invalid-profile message is wrong: ${bad_err}")
endif()
