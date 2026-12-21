cmake_minimum_required(VERSION 3.25)

if(NOT MOSAIC)
    message(FATAL_ERROR "MOSAIC is required")
endif()
if(NOT WORK_DIR)
    message(FATAL_ERROR "WORK_DIR is required")
endif()

file(MAKE_DIRECTORY "${WORK_DIR}")

function(escape_json value out)
    string(REPLACE "\\" "\\\\" escaped "${value}")
    string(REPLACE "\"" "\\\"" escaped "${escaped}")
    string(REPLACE "\n" "\\n" escaped "${escaped}")
    string(REPLACE "\r" "\\r" escaped "${escaped}")
    string(REPLACE "\t" "\\t" escaped "${escaped}")
    set(${out} "${escaped}" PARENT_SCOPE)
endfunction()

function(append_frame payload)
    string(LENGTH "${payload}" payload_length)
    set(input "${input}Content-Length: ${payload_length}\r\n\r\n${payload}" PARENT_SCOPE)
endfunction()

function(did_open_payload uri source out)
    escape_json("${source}" escaped)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\",\"languageId\":\"mosaic\",\"version\":1,\"text\":\"${escaped}\"}}}"
        PARENT_SCOPE
    )
endfunction()

function(did_change_payload uri version source out)
    escape_json("${source}" escaped)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didChange\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\",\"version\":${version}},\"contentChanges\":[{\"text\":\"${escaped}\"}]}}"
        PARENT_SCOPE
    )
endfunction()

function(hover_payload id uri line character out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/hover\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"position\":{\"line\":${line},\"character\":${character}}}}"
        PARENT_SCOPE
    )
endfunction()

function(definition_payload id uri line character out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/definition\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"position\":{\"line\":${line},\"character\":${character}}}}"
        PARENT_SCOPE
    )
endfunction()

function(semantic_tokens_payload id uri out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/semanticTokens/full\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"}}}"
        PARENT_SCOPE
    )
endfunction()

function(inlay_hint_payload id uri start_line start_character end_line end_character out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/inlayHint\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"range\":{\"start\":{\"line\":${start_line},\"character\":${start_character}},\"end\":{\"line\":${end_line},\"character\":${end_character}}}}}"
        PARENT_SCOPE
    )
endfunction()

function(completion_payload id uri line character out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/completion\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"position\":{\"line\":${line},\"character\":${character}}}}"
        PARENT_SCOPE
    )
endfunction()

function(references_payload id uri line character include_declaration out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/references\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"position\":{\"line\":${line},\"character\":${character}},\"context\":{\"includeDeclaration\":${include_declaration}}}}"
        PARENT_SCOPE
    )
endfunction()

function(rename_payload id uri line character new_name out)
    escape_json("${new_name}" escaped_name)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/rename\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"position\":{\"line\":${line},\"character\":${character}},\"newName\":\"${escaped_name}\"}}"
        PARENT_SCOPE
    )
endfunction()

function(code_action_payload id uri start_line start_character end_line end_character out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/codeAction\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"range\":{\"start\":{\"line\":${start_line},\"character\":${start_character}},\"end\":{\"line\":${end_line},\"character\":${end_character}}},\"context\":{\"diagnostics\":[]}}}"
        PARENT_SCOPE
    )
endfunction()

function(document_symbol_payload id uri out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/documentSymbol\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"}}}"
        PARENT_SCOPE
    )
endfunction()

function(workspace_symbol_payload id query out)
    escape_json("${query}" escaped_query)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"workspace/symbol\",\"params\":{\"query\":\"${escaped_query}\"}}"
        PARENT_SCOPE
    )
endfunction()

function(signature_help_payload id uri line character out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/signatureHelp\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"position\":{\"line\":${line},\"character\":${character}}}}"
        PARENT_SCOPE
    )
endfunction()

function(folding_range_payload id uri out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/foldingRange\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"}}}"
        PARENT_SCOPE
    )
endfunction()

function(diagnostic_payload id uri out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/diagnostic\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"}}}"
        PARENT_SCOPE
    )
endfunction()

function(highlight_payload id uri line character out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/documentHighlight\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"position\":{\"line\":${line},\"character\":${character}}}}"
        PARENT_SCOPE
    )
endfunction()

function(code_lens_payload id uri out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/codeLens\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"}}}"
        PARENT_SCOPE
    )
endfunction()

function(formatting_payload id uri out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/formatting\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"options\":{\"tabSize\":4,\"insertSpaces\":true}}}"
        PARENT_SCOPE
    )
endfunction()

function(call_hierarchy_prepare_payload id uri line character out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"textDocument/prepareCallHierarchy\",\"params\":{\"textDocument\":{\"uri\":\"${uri}\"},\"position\":{\"line\":${line},\"character\":${character}}}}"
        PARENT_SCOPE
    )
endfunction()

function(call_hierarchy_incoming_payload id item out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"callHierarchy/incomingCalls\",\"params\":{\"item\":${item}}}"
        PARENT_SCOPE
    )
endfunction()

function(call_hierarchy_outgoing_payload id item out)
    set(${out}
        "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"callHierarchy/outgoingCalls\",\"params\":{\"item\":${item}}}"
        PARENT_SCOPE
    )
endfunction()

function(count_occurrences haystack needle out)
    set(count 0)
    set(rest "${haystack}")
    while(TRUE)
        string(FIND "${rest}" "${needle}" found)
        if(found EQUAL -1)
            break()
        endif()
        math(EXPR count "${count} + 1")
        string(LENGTH "${needle}" needle_length)
        math(EXPR next "${found} + ${needle_length}")
        string(SUBSTRING "${rest}" ${next} -1 rest)
    endwhile()
    set(${out} ${count} PARENT_SCOPE)
endfunction()

function(run_lsp input_text out)
    file(WRITE "${WORK_DIR}/input.jsonrpc" "${input_text}")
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

    set(${out} "${output}" PARENT_SCOPE)
endfunction()

function(expect_contains haystack needle)
    string(FIND "${haystack}" "${needle}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "missing ${needle} in mosaic lsp output:\n${haystack}")
    endif()
endfunction()

function(expect_absent haystack needle)
    string(FIND "${haystack}" "${needle}" found)
    if(NOT found EQUAL -1)
        message(FATAL_ERROR "unexpected ${needle} in mosaic lsp output:\n${haystack}")
    endif()
endfunction()

function(completion_chunk output id out)
    string(FIND "${output}" "\"id\":${id},\"result\":{\"isIncomplete\":false,\"items\":[" start)
    if(start EQUAL -1)
        message(FATAL_ERROR "missing completion response ${id}:\n${output}")
    endif()
    string(SUBSTRING "${output}" ${start} 4000 chunk)
    set(${out} "${chunk}" PARENT_SCOPE)
endfunction()

set(malformed [=[{"jsonrpc":]=])
set(unknown [=[{"jsonrpc":"2.0","id":9,"method":"mosaic/nope"}]=])
set(initialize [=[{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"processId":null,"rootUri":null,"capabilities":{}}}]=])
set(initialized [=[{"jsonrpc":"2.0","method":"initialized","params":{}}]=])
set(shutdown [=[{"jsonrpc":"2.0","id":2,"method":"shutdown"}]=])
set(exit_message [=[{"jsonrpc":"2.0","method":"exit"}]=])

function(id_chunk output id next_id out)
    string(FIND "${output}" "\"id\":${id},\"result\":" start)
    if(start EQUAL -1)
        message(FATAL_ERROR "missing response ${id} in mosaic lsp output:\n${output}")
    endif()
    string(FIND "${output}" "\"id\":${next_id}," stop)
    if(stop EQUAL -1)
        message(FATAL_ERROR "missing response ${next_id} in mosaic lsp output:\n${output}")
    endif()
    math(EXPR length "${stop} - ${start}")
    string(SUBSTRING "${output}" ${start} ${length} chunk)
    set(${out} "${chunk}" PARENT_SCOPE)
endfunction()

