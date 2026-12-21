cmake_minimum_required(VERSION 3.25)

foreach(required REPO WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "llvm_fetch.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/prefix/lib/cmake/llvm")
file(MAKE_DIRECTORY "${WORK_DIR}/prefix/lib/clang/22/include")
file(WRITE "${WORK_DIR}/prefix/lib/cmake/llvm/LLVMConfig.cmake" "# fixture\n")
file(WRITE "${WORK_DIR}/prefix/lib/clang/22/include/stddef.h" "typedef __SIZE_TYPE__ size_t;\n")
execute_process(
    COMMAND tar -czf "${WORK_DIR}/prefix.tar.gz" -C "${WORK_DIR}" prefix
    RESULT_VARIABLE tar_code
)
if(NOT tar_code EQUAL 0)
    message(FATAL_ERROR "cannot create LLVM fixture archive")
endif()
file(SHA256 "${WORK_DIR}/prefix.tar.gz" archive_sha)

file(WRITE "${WORK_DIR}/llvm.json" "{
  \"version\": \"22.1.8\",
  \"host\": \"x86_64-unknown-linux-gnu\",
  \"host_artifacts\": {
    \"x86_64-unknown-linux-gnu\": {
      \"archive\": \"prefix.tar.gz\",
      \"sha256\": \"${archive_sha}\"
    }
  }
}
")

execute_process(
    COMMAND python3 "${REPO}/tools/toolchain/fetch_llvm.py"
        "${WORK_DIR}/installed" "${WORK_DIR}/prefix.tar.gz" "${WORK_DIR}/llvm.json"
    OUTPUT_VARIABLE fetch_out
    ERROR_VARIABLE fetch_err
    RESULT_VARIABLE fetch_code
)
if(NOT fetch_code EQUAL 0)
    message(FATAL_ERROR "LLVM fetch failed:\n${fetch_out}${fetch_err}")
endif()
if(NOT EXISTS "${WORK_DIR}/installed/lib/cmake/llvm/LLVMConfig.cmake"
    OR NOT EXISTS "${WORK_DIR}/installed/lib/clang/22/include/stddef.h")
    message(FATAL_ERROR "LLVM fetch did not install the expected prefix")
endif()

file(WRITE "${WORK_DIR}/llvm-bad.json" "{
  \"version\": \"22.1.8\",
  \"host\": \"x86_64-unknown-linux-gnu\",
  \"host_artifacts\": {
    \"x86_64-unknown-linux-gnu\": {
      \"archive\": \"prefix.tar.gz\",
      \"sha256\": \"deadbeef\"
    }
  }
}
")
execute_process(
    COMMAND python3 "${REPO}/tools/toolchain/fetch_llvm.py"
        "${WORK_DIR}/rejected" "${WORK_DIR}/prefix.tar.gz" "${WORK_DIR}/llvm-bad.json"
    OUTPUT_VARIABLE bad_out
    ERROR_VARIABLE bad_err
    RESULT_VARIABLE bad_code
)
if(bad_code EQUAL 0 OR NOT bad_err MATCHES "sha256 mismatch")
    message(FATAL_ERROR "LLVM fetch accepted a bad digest:\n${bad_out}${bad_err}")
endif()
file(WRITE "${WORK_DIR}/llvm-url.json" "{
  \"version\": \"22.1.8\",
  \"host\": \"x86_64-unknown-linux-gnu\",
  \"host_artifacts\": {
    \"x86_64-unknown-linux-gnu\": {
      \"archive\": \"prefix-from-url.tar.gz\",
      \"sha256\": \"${archive_sha}\",
      \"url\": \"file://${WORK_DIR}/prefix.tar.gz\"
    }
  }
}
")
execute_process(
    COMMAND python3 "${REPO}/tools/toolchain/fetch_llvm.py"
        "${WORK_DIR}/installed-url" "${WORK_DIR}/missing-from-url.tar.gz" "${WORK_DIR}/llvm-url.json"
    OUTPUT_VARIABLE url_out
    ERROR_VARIABLE url_err
    RESULT_VARIABLE url_code
)
if(NOT url_code EQUAL 0)
    message(FATAL_ERROR "LLVM fetch from manifest URL failed:\n${url_out}${url_err}")
endif()
if(NOT EXISTS "${WORK_DIR}/installed-url/lib/cmake/llvm/LLVMConfig.cmake")
    message(FATAL_ERROR "LLVM URL fetch did not install the prefix")
endif()
