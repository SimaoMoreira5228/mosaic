cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR REPO)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "msvc_sdk_live.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(cache "${WORK_DIR}/cache/x86_64-windows-msvc")
set(package_id "Microsoft.VC.14.44.17.14.CRT.Headers.base")

file(READ "${REPO}/toolchain/msvc.json" toolchain_manifest)
string(JSON channel ERROR_VARIABLE channel_error GET "${toolchain_manifest}" channel)
if(channel_error)
    message(FATAL_ERROR "cannot read channel configuration: ${channel_error}")
endif()
file(WRITE "${WORK_DIR}/live.json" "{
  \"channel\": ${channel},
  \"packages\": [\"${package_id}\"]
}
")

function(run_fetch out_var err_var)
    execute_process(
        COMMAND "${MOSAIC}" fetch-msvc-sdk
            --target x86_64-windows-msvc
            --accept-license
            --manifest "${WORK_DIR}/live.json"
            --cache-dir "${WORK_DIR}/cache"
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err
        RESULT_VARIABLE code
        TIMEOUT 300
    )
    if(NOT code EQUAL 0)
        message(FATAL_ERROR "live fetch-msvc-sdk failed (${code}):\n${out}${err}")
    endif()
    set(${out_var} "${out}" PARENT_SCOPE)
    set(${err_var} "${err}" PARENT_SCOPE)
endfunction()

run_fetch(first_out first_err)
if(NOT first_out MATCHES "verified VisualStudio\\.channel\\.json")
    message(FATAL_ERROR "live fetch did not verify the channel manifest:\n${first_out}")
endif()
if(NOT first_out MATCHES "verified VisualStudio\\.vsman")
    message(FATAL_ERROR "live fetch did not verify VisualStudio.vsman:\n${first_out}")
endif()
if(NOT first_out MATCHES "resolved ${package_id}: ([^ ]+) ([0-9a-f]+)")
    message(FATAL_ERROR "live fetch did not resolve ${package_id}:\n${first_out}")
endif()
set(payload_name "${CMAKE_MATCH_1}")
set(payload_hash "${CMAKE_MATCH_2}")
set(payload_path "${cache}/packages/${package_id}/${payload_name}")
if(NOT EXISTS "${payload_path}")
    message(FATAL_ERROR "live fetch did not cache ${payload_path}")
endif()
file(SHA256 "${payload_path}" actual_hash)
if(NOT actual_hash STREQUAL payload_hash)
    message(FATAL_ERROR "cached live payload digest mismatch: ${actual_hash} != ${payload_hash}")
endif()

execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 2)
file(TIMESTAMP "${payload_path}" before_reuse "%s" UTC)
run_fetch(reuse_out reuse_err)
file(TIMESTAMP "${payload_path}" after_reuse "%s" UTC)
if(NOT before_reuse STREQUAL after_reuse)
    message(FATAL_ERROR "live cache reuse rewrote the cached payload")
endif()

file(WRITE "${payload_path}" "tampered live payload\n")
run_fetch(repaired_out repaired_err)
file(SHA256 "${payload_path}" repaired_hash)
if(NOT repaired_hash STREQUAL payload_hash)
    message(FATAL_ERROR "live tamper repair did not restore the payload: ${repaired_hash} != ${payload_hash}")
endif()
message(STATUS "live Microsoft SDK manifest fetch, cache reuse and tamper repair passed for ${payload_name}")
