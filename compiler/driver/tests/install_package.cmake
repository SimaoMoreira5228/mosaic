foreach(required BUILD_DIR WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "install_package.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

execute_process(
    COMMAND cmake --install "${BUILD_DIR}" --prefix "${WORK_DIR}/prefix"
    OUTPUT_VARIABLE install_out
    ERROR_VARIABLE install_err
    RESULT_VARIABLE install_code
)
if(NOT install_code EQUAL 0)
    message(FATAL_ERROR "cmake --install failed:\n${install_out}${install_err}")
endif()

foreach(relative IN ITEMS
    bin/mosaic
    share/mosaic/clang/22/include/stddef.h
    share/mosaic/llvm.json
    share/mosaic/sysroots.json
    share/mosaic/msvc.json
    share/mosaic/darwin.json
    share/mosaic/glibc.json)
    if(NOT EXISTS "${WORK_DIR}/prefix/${relative}")
        message(FATAL_ERROR "installed prefix is missing ${relative}")
    endif()
endforeach()

execute_process(
    COMMAND "${WORK_DIR}/prefix/bin/mosaic" --version
    OUTPUT_VARIABLE version_out
    RESULT_VARIABLE version_code
)
if(NOT version_code EQUAL 0 OR NOT version_out MATCHES "embedded llvm/clang 22\\.1\\.8")
    message(FATAL_ERROR "installed mosaic --version failed:\n${version_out}")
endif()

file(WRITE "${WORK_DIR}/main.c" "int main(void) { return 0; }\n")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env
        "PATH=/nonexistent"
        "TMPDIR=${WORK_DIR}"
        "MOSAIC_CACHE=off"
        "${WORK_DIR}/prefix/bin/mosaic" cc -o "${WORK_DIR}/program" "${WORK_DIR}/main.c"
    OUTPUT_VARIABLE cc_out
    ERROR_VARIABLE cc_err
    RESULT_VARIABLE cc_code
)
if(NOT cc_code EQUAL 0)
    message(FATAL_ERROR "installed mosaic cc failed:\n${cc_out}${cc_err}")
endif()
execute_process(
    COMMAND "${WORK_DIR}/program"
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0)
    message(FATAL_ERROR "installed compiled program failed: ${run_code}")
endif()
