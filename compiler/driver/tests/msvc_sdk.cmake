cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "msvc_sdk.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/fixture")

file(WRITE "${WORK_DIR}/fixture/crt.bin" "crt payload\n")
file(WRITE "${WORK_DIR}/fixture/sdk.bin" "sdk payload\n")
file(SHA256 "${WORK_DIR}/fixture/crt.bin" crt_sha)
file(SHA256 "${WORK_DIR}/fixture/sdk.bin" sdk_sha)

file(WRITE "${WORK_DIR}/fixture/vs.manifest.json" "{
  \"packages\": [
    {
      \"id\": \"Microsoft.VC.Test.CRT\",
      \"payloads\": [
        {
          \"fileName\": \"crt.bin\",
          \"url\": \"file://${WORK_DIR}/fixture/crt.bin\",
          \"sha256\": \"${crt_sha}\"
        }
      ]
    },
    {
      \"id\": \"Win11SDK_Test\",
      \"payloads\": [
        {
          \"fileName\": \"sdk.bin\",
          \"url\": \"file://${WORK_DIR}/fixture/sdk.bin\",
          \"sha256\": \"${sdk_sha}\"
        }
      ]
    },
    {
      \"id\": \"Unselected.Package\",
      \"payloads\": [
        {
          \"fileName\": \"missing.bin\",
          \"url\": \"file://${WORK_DIR}/fixture/missing.bin\",
          \"sha256\": \"0000000000000000000000000000000000000000000000000000000000000000\"
        }
      ]
    }
  ]
}
")
file(SHA256 "${WORK_DIR}/fixture/vs.manifest.json" manifest_sha)

file(WRITE "${WORK_DIR}/fixture/channel.json" "{
  \"channelItems\": [
    {
      \"id\": \"Microsoft.VisualStudio.Manifests.Test\",
      \"type\": \"Manifest\",
      \"payloads\": [
        {
          \"fileName\": \"Test.vsman\",
          \"sha256\": \"${manifest_sha}\",
          \"url\": \"file://${WORK_DIR}/fixture/vs.manifest.json\"
        }
      ]
    }
  ]
}
")
file(SHA256 "${WORK_DIR}/fixture/channel.json" channel_sha)

file(WRITE "${WORK_DIR}/fixture/msvc.json" "{
  \"channel\": {
    \"manifest\": \"file://${WORK_DIR}/fixture/channel.json\",
    \"sha256\": \"${channel_sha}\"
  },
  \"packages\": [\"Microsoft.VC.Test.*\", \"Win11SDK_*\"]
}
")

execute_process(
    COMMAND "${MOSAIC}" fetch-msvc-sdk
        --target x86_64-windows-msvc
        --accept-license
        --manifest "${WORK_DIR}/fixture/msvc.json"
        --cache-dir "${WORK_DIR}/cache"
    OUTPUT_VARIABLE fetch_out
    ERROR_VARIABLE fetch_err
    RESULT_VARIABLE fetch_code
)
if(NOT fetch_code EQUAL 0)
    message(FATAL_ERROR "fetch-msvc-sdk failed:\n${fetch_out}${fetch_err}")
endif()

set(cache "${WORK_DIR}/cache/x86_64-windows-msvc")
file(READ "${cache}/packages/Microsoft.VC.Test.CRT/crt.bin" crt_content)
file(READ "${cache}/packages/Win11SDK_Test/sdk.bin" sdk_content)
if(NOT crt_content STREQUAL "crt payload\n" OR NOT sdk_content STREQUAL "sdk payload\n")
    message(FATAL_ERROR "resolved payload contents are wrong:\n${fetch_out}")
endif()
if(EXISTS "${cache}/packages/Unselected.Package/missing.bin")
    message(FATAL_ERROR "unselected package payload was downloaded")
endif()
if(NOT fetch_out MATCHES "resolved Microsoft.VC.Test.CRT: crt.bin ${crt_sha}")
    message(FATAL_ERROR "resolver output lacks the CRT payload:\n${fetch_out}")
endif()

file(REMOVE "${WORK_DIR}/fixture/crt.bin" "${WORK_DIR}/fixture/sdk.bin")
execute_process(
    COMMAND "${MOSAIC}" fetch-msvc-sdk
        --target x86_64-windows-msvc
        --accept-license
        --manifest "${WORK_DIR}/fixture/msvc.json"
        --cache-dir "${WORK_DIR}/cache"
    OUTPUT_VARIABLE reuse_out
    ERROR_VARIABLE reuse_err
    RESULT_VARIABLE reuse_code
)
if(NOT reuse_code EQUAL 0)
    message(FATAL_ERROR "cached reuse failed without source payloads:\n${reuse_out}${reuse_err}")
endif()
file(WRITE "${WORK_DIR}/fixture/crt.bin" "crt payload\n")
file(WRITE "${WORK_DIR}/fixture/sdk.bin" "sdk payload\n")

file(WRITE "${cache}/packages/Microsoft.VC.Test.CRT/crt.bin" "tampered\n")
execute_process(
    COMMAND "${MOSAIC}" fetch-msvc-sdk
        --target x86_64-windows-msvc
        --accept-license
        --manifest "${WORK_DIR}/fixture/msvc.json"
        --cache-dir "${WORK_DIR}/cache"
    OUTPUT_VARIABLE refetch_out
    ERROR_VARIABLE refetch_err
    RESULT_VARIABLE refetch_code
)
if(NOT refetch_code EQUAL 0)
    message(FATAL_ERROR "cached payload repair failed:\n${refetch_out}${refetch_err}")
endif()
file(READ "${cache}/packages/Microsoft.VC.Test.CRT/crt.bin" repaired_content)
if(NOT repaired_content STREQUAL "crt payload\n")
    message(FATAL_ERROR "fetch-msvc-sdk did not repair a tampered cache entry")
endif()

execute_process(
    COMMAND "${MOSAIC}" fetch-msvc-sdk
        --target x86_64-windows-msvc
        --manifest "${WORK_DIR}/fixture/msvc.json"
        --cache-dir "${WORK_DIR}/cache"
    OUTPUT_VARIABLE refused_out
    ERROR_VARIABLE refused_err
    RESULT_VARIABLE refused_code
)
if(refused_code EQUAL 0 OR NOT refused_err MATCHES "accept-license")
    message(FATAL_ERROR "license refusal was not enforced:\n${refused_out}${refused_err}")
endif()
