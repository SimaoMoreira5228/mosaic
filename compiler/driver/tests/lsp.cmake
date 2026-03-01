if(NOT MOSAIC)
    message(FATAL_ERROR "MOSAIC is required")
endif()
if(NOT WORK_DIR)
    message(FATAL_ERROR "WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${WORK_DIR}")

set(source_path "${WORK_DIR}/bad.mos")
file(WRITE "${source_path}" "fn f() -> i32 {\n    return true;\n}\n")
file(READ "${source_path}" source_text)

string(REPLACE "\\" "\\\\" source_json "${source_text}")
string(REPLACE "\"" "\\\"" source_json "${source_json}")
string(REPLACE "\n" "\\n" source_json "${source_json}")
string(REPLACE "\r" "\\r" source_json "${source_json}")
string(REPLACE "\t" "\\t" source_json "${source_json}")

set(uri "file://${source_path}")

set(malformed [=[{"jsonrpc":]=])
set(unknown [=[{"jsonrpc":"2.0","id":9,"method":"mosaic/nope"}]=])
set(initialize [=[{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"processId":null,"rootUri":null,"capabilities":{}}}]=])
set(initialized [=[{"jsonrpc":"2.0","method":"initialized","params":{}}]=])
set(did_open "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\",\"languageId\":\"mosaic\",\"version\":1,\"text\":\"${source_json}\"}}}")
set(shutdown [=[{"jsonrpc":"2.0","id":2,"method":"shutdown"}]=])
set(exit_message [=[{"jsonrpc":"2.0","method":"exit"}]=])

set(input "")
foreach(payload IN ITEMS "${malformed}" "${unknown}" "${initialize}" "${initialized}" "${did_open}" "${shutdown}" "${exit_message}")
    string(LENGTH "${payload}" payload_length)
    string(APPEND input "Content-Length: ${payload_length}\r\n\r\n${payload}")
endforeach()

file(WRITE "${WORK_DIR}/input.jsonrpc" "${input}")

execute_process(
    COMMAND "${MOSAIC}" lsp
    INPUT_FILE "${WORK_DIR}/input.jsonrpc"
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error_output
    RESULT_VARIABLE result
    TIMEOUT 60
)

if(NOT result EQUAL 0)
    message(FATAL_ERROR "mosaic lsp exited with ${result}\nstderr:\n${error_output}")
endif()

foreach(needle IN ITEMS
    "\"code\":-32700"
    "\"code\":-32601"
    "\"id\":1"
    "\"textDocumentSync\""
    "\"method\":\"textDocument/publishDiagnostics\""
    "\"code\":\"E-TYPE-MISMATCH\""
    "\"source\":\"mosaic\""
    "\"line\":1"
    "\"character\":11"
)
    string(FIND "${output}" "${needle}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "missing ${needle} in mosaic lsp output:\n${output}\nstderr:\n${error_output}")
    endif()
endforeach()
