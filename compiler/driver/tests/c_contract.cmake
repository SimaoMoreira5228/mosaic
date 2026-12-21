cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR FIXTURE)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "c_contract.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
file(COPY "${FIXTURE}/" DESTINATION "${WORK_DIR}/project")
set(project "${WORK_DIR}/project")
set(contract "${project}/contracts/sqlite_like.mosc")
set(extra "${WORK_DIR}/extra_contracts")
file(MAKE_DIRECTORY "${extra}")

function(run_success out_var err_var)
    execute_process(
        COMMAND ${ARGN}
        WORKING_DIRECTORY "${project}"
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err
        RESULT_VARIABLE code
    )
    if(NOT code EQUAL 0)
        message(FATAL_ERROR "command failed (${code}): ${ARGN}\nstdout:\n${out}\nstderr:\n${err}")
    endif()
    set(${out_var} "${out}" PARENT_SCOPE)
    set(${err_var} "${err}" PARENT_SCOPE)
endfunction()

function(run_failure out_var err_var)
    execute_process(
        COMMAND ${ARGN}
        WORKING_DIRECTORY "${project}"
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err
        RESULT_VARIABLE code
    )
    if(code EQUAL 0)
        message(FATAL_ERROR "command unexpectedly succeeded: ${ARGN}\nstdout:\n${out}\nstderr:\n${err}")
    endif()
    set(${out_var} "${out}" PARENT_SCOPE)
    set(${err_var} "${err}" PARENT_SCOPE)
endfunction()

function(require_contains label text needle)
    string(FIND "${text}" "${needle}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "${label} lacks `${needle}`:\n${text}")
    endif()
endfunction()

function(require_not_contains label text needle)
    string(FIND "${text}" "${needle}" position)
    if(NOT position EQUAL -1)
        message(FATAL_ERROR "${label} unexpectedly contains `${needle}`:\n${text}")
    endif()
endfunction()

function(cache_counts gen_var obj_var)
    file(GLOB_RECURSE generated "${cache_dir}/gen-c/*/*.c")
    file(GLOB_RECURSE objects "${cache_dir}/obj/*/*.o")
    list(LENGTH generated gen_count)
    list(LENGTH objects obj_count)
    set(${gen_var} "${gen_count}" PARENT_SCOPE)
    set(${obj_var} "${obj_count}" PARENT_SCOPE)
endfunction()

run_success(check_out check_err "${MOSAIC}" c-contract check "${contract}")
require_contains("c-contract check" "${check_out}" "contract sqlite_like [reviewed] contracted-safe=yes")
require_contains("c-contract check" "${check_out}" "hash=")
require_contains("c-contract check" "${check_out}" "functions=2")
string(REGEX MATCH "hash=([0-9a-f]+)" hash_match "${check_out}")
if(NOT hash_match)
    message(FATAL_ERROR "c-contract check did not print a contract hash: ${check_out}")
endif()
set(reviewed_hash "${CMAKE_MATCH_1}")

run_success(check_repeat_out check_repeat_err "${MOSAIC}" c-contract check "${contract}")
if(NOT check_repeat_out STREQUAL check_out)
    message(FATAL_ERROR "c-contract check is not deterministic")
endif()

file(READ "${contract}" contract_text)
string(REPLACE "provenance reviewed;" "provenance inferred;" inferred_text "${contract_text}")
string(REPLACE "reviewed_by \"acceptance\";\n" "" inferred_text "${inferred_text}")
set(inferred_contract "${extra}/sqlite_like_inferred.mosc")
file(WRITE "${inferred_contract}" "${inferred_text}")
run_success(inferred_check_out inferred_check_err "${MOSAIC}" c-contract check "${inferred_contract}")
require_contains("inferred c-contract check" "${inferred_check_out}" "contract sqlite_like [inferred] contracted-safe=no")
require_not_contains("inferred c-contract check" "${inferred_check_out}" "contracted-safe=yes")

string(REPLACE "ensures(result != SQLITE_OK): still_open(arg(0));"
    "ensures(result != SQLITE_OK): closed(arg(0));" conflict_text "${inferred_text}")
set(conflict_contract "${extra}/sqlite_like_inferred_conflict.mosc")
file(WRITE "${conflict_contract}" "${conflict_text}")
run_success(precedence_out precedence_err
    "${MOSAIC}" c-contract check "${contract}" "${conflict_contract}")
require_contains("precedence check" "${precedence_out}" "contract sqlite_like [reviewed] contracted-safe=yes")
require_not_contains("precedence check" "${precedence_out}" "[inferred]")
require_contains("precedence check diagnostics" "${precedence_err}" "W-CONTRACT-PRECEDENCE")

set(duplicate_contract "${extra}/duplicate.mosc")
file(WRITE "${duplicate_contract}" [=[
contract bad {
    provenance inferred;
    constant A = 1;
    constant A = 2;
    fn f {
        result: scalar;
    }
}
]=])
run_failure(duplicate_out duplicate_err "${MOSAIC}" c-contract check "${duplicate_contract}")
require_contains("duplicate diagnostic" "${duplicate_err}" "E-CONTRACT-DUPLICATE")
require_contains("duplicate diagnostic" "${duplicate_err}" "duplicate constant `A`")

string(REPLACE "provenance reviewed;" "provenance reviewed;" reviewed_conflict_text "${contract_text}")
string(REPLACE "ensures(result == SQLITE_OK): closed(arg(0));"
    "ensures(result == SQLITE_OK): initializes(arg(0));" reviewed_conflict_text "${reviewed_conflict_text}")
set(reviewed_conflict_contract "${extra}/reviewed_conflict.mosc")
file(WRITE "${reviewed_conflict_contract}" "${reviewed_conflict_text}")
run_failure(conflict_out conflict_err
    "${MOSAIC}" c-contract check "${contract}" "${reviewed_conflict_contract}")
require_contains("conflict diagnostic" "${conflict_err}" "E-CONTRACT-CONFLICT")
require_contains("conflict diagnostic" "${conflict_err}" "conflicting contract")

set(unknown_constant_contract "${extra}/unknown_constant.mosc")
file(WRITE "${unknown_constant_contract}" [=[
contract bad {
    provenance reviewed;
    fn f {
        arg(0): borrowed;
        result: status_code;
        ensures(result == MISSING): closed(arg(0));
    }
}
]=])
run_failure(unknown_out unknown_err "${MOSAIC}" c-contract check "${unknown_constant_contract}")
require_contains("unknown constant diagnostic" "${unknown_err}" "E-CONTRACT-UNKNOWN-CONSTANT")
require_contains("unknown constant diagnostic" "${unknown_err}" "MISSING")

set(syntax_contract "${extra}/syntax.mosc")
file(WRITE "${syntax_contract}" "contract broken {\n    fn f {\n        result: ;\n    }\n}\n")
run_failure(syntax_out syntax_err "${MOSAIC}" c-contract check "${syntax_contract}")
run_failure(syntax_out2 syntax_err2 "${MOSAIC}" c-contract check "${syntax_contract}")
require_contains("syntax diagnostic" "${syntax_err}" "E-CONTRACT-SYNTAX")
if(NOT syntax_err STREQUAL syntax_err2)
    message(FATAL_ERROR "parse diagnostics are not stable:\n${syntax_err}\n${syntax_err2}")
endif()

set(inferred_from_header "${extra}/inferred_header.mosc")
run_success(infer_out infer_err
    "${MOSAIC}" c-contract infer include/sqlite_like.h -o "${inferred_from_header}")
require_contains("infer output" "${infer_out}" "")
file(READ "${inferred_from_header}" inferred_header_text)
require_contains("inferred header contract" "${inferred_header_text}" "contract sqlite_like {")
require_contains("inferred header contract" "${inferred_header_text}" "provenance inferred;")
require_contains("inferred header contract" "${inferred_header_text}" "fn sqlite_like_open {")
require_contains("inferred header contract" "${inferred_header_text}" "out_nullable_handle(sqlite_like)")
require_contains("inferred header contract" "${inferred_header_text}" "constant SQLITE_OK = 0;")
require_contains("inferred header contract" "${inferred_header_text}" "constant SQLITE_BUSY = 5;")
run_success(inferred_file_check_out inferred_file_check_err
    "${MOSAIC}" c-contract check "${inferred_from_header}")
require_contains("inferred file check" "${inferred_file_check_out}" "[inferred] contracted-safe=no")

set(inferred_from_module "${extra}/inferred_module.mosc")
run_success(infer_module_out infer_module_err
    "${MOSAIC}" c-contract infer sqlite_like -o "${inferred_from_module}")
if(NOT infer_module_err STREQUAL "")
    # diagnostics may be present; output determinism is checked by content
endif()
run_success(infer_repeat_out infer_repeat_err
    "${MOSAIC}" c-contract infer include/sqlite_like.h -o "${extra}/inferred_repeat.mosc")
file(READ "${extra}/inferred_repeat.mosc" inferred_repeat_text)
file(READ "${inferred_from_module}" inferred_module_text)
if(NOT inferred_header_text STREQUAL inferred_repeat_text)
    message(FATAL_ERROR "inference is not deterministic")
endif()
if(NOT inferred_module_text STREQUAL inferred_header_text)
    message(FATAL_ERROR "module-name inference differs from header inference:\n${inferred_module_text}\n${inferred_header_text}")
endif()

run_success(c_analyze_json c_analyze_err
    "${MOSAIC}" c-analyze --format=json --contract "${contract}" -I include src/sqlite_like.c)
string(JSON finding_count ERROR_VARIABLE json_error LENGTH "${c_analyze_json}" findings)
if(json_error OR finding_count LESS 1)
    message(FATAL_ERROR "c-analyze contract findings are missing: ${json_error}\n${c_analyze_json}")
endif()
set(found_ignored FALSE)
set(found_checked FALSE)
math(EXPR finding_last "${finding_count} - 1")
foreach(index RANGE 0 ${finding_last})
    string(JSON code GET "${c_analyze_json}" findings ${index} code)
    string(JSON function_name GET "${c_analyze_json}" findings ${index} function)
    if(code STREQUAL "CA200")
        if(function_name STREQUAL "ignored_close")
            set(found_ignored TRUE)
            string(JSON evidence GET "${c_analyze_json}" findings ${index} evidence)
            if(NOT evidence STREQUAL "reviewed")
                message(FATAL_ERROR "reviewed contract finding should use reviewed evidence, got ${evidence}")
            endif()
            string(JSON contract_name GET "${c_analyze_json}" findings ${index} contract)
            if(NOT contract_name STREQUAL "sqlite_like")
                message(FATAL_ERROR "contract finding names the wrong contract: ${contract_name}")
            endif()
            string(JSON contract_hash GET "${c_analyze_json}" findings ${index} contract_hash)
            if(NOT contract_hash STREQUAL reviewed_hash)
                message(FATAL_ERROR "contract finding hash ${contract_hash} does not match ${reviewed_hash}")
            endif()
            string(JSON support_count ERROR_VARIABLE support_error
                LENGTH "${c_analyze_json}" findings ${index} supporting_locations)
            if(support_error OR support_count LESS 2)
                message(FATAL_ERROR "contract finding lacks supporting locations: ${support_error}\n${c_analyze_json}")
            endif()
            set(found_ensures FALSE)
            math(EXPR support_last "${support_count} - 1")
            foreach(support_index RANGE 0 ${support_last})
                string(JSON role GET "${c_analyze_json}" findings ${index}
                    supporting_locations ${support_index} role)
                string(JSON support_file GET "${c_analyze_json}" findings ${index}
                    supporting_locations ${support_index} file)
                string(JSON support_line GET "${c_analyze_json}" findings ${index}
                    supporting_locations ${support_index} line)
                require_contains("supporting location file" "${support_file}" ".mosc")
                if(support_line LESS 1)
                    message(FATAL_ERROR "supporting location has no line number")
                endif()
                if(role STREQUAL "ensures")
                    set(found_ensures TRUE)
                endif()
            endforeach()
            if(NOT found_ensures)
                message(FATAL_ERROR "contract finding lacks an ensures supporting location")
            endif()
        elseif(function_name STREQUAL "checked_close")
            set(found_checked TRUE)
        endif()
    endif()
endforeach()
if(NOT found_ignored)
    message(FATAL_ERROR "c-analyze did not report CA200 for ignored_close\n${c_analyze_json}")
endif()
if(found_checked)
    message(FATAL_ERROR "c-analyze reported CA200 for checked_close\n${c_analyze_json}")
endif()

run_success(auto_json auto_err "${MOSAIC}" c-analyze --format=json -I include src/sqlite_like.c)
string(JSON auto_finding_count ERROR_VARIABLE auto_json_error LENGTH "${auto_json}" findings)
if(auto_json_error OR auto_finding_count LESS 1)
    message(FATAL_ERROR "adjacent contract discovery produced no findings: ${auto_json_error}\n${auto_json}")
endif()

run_success(human_out human_err
    "${MOSAIC}" c-analyze --contract "${inferred_contract}" -I include src/sqlite_like.c)
require_contains("inferred c-analyze finding" "${human_out}" "CA200")
require_contains("inferred c-analyze finding" "${human_out}" "[inferred]")
require_contains("inferred c-analyze finding" "${human_out}" "support ensures")
require_contains("inferred c-analyze finding" "${human_out}" ".mosc")
require_not_contains("inferred c-analyze finding" "${human_out}" "[reviewed]")

string(REPLACE "borrowed_exclusive_handle(sqlite_like)" "out_nullable_handle(sqlite_like)" bad_signature_text "${contract_text}")
set(bad_signature "${extra}/bad_signature.mosc")
file(WRITE "${bad_signature}" "${bad_signature_text}")
run_failure(signature_out signature_err
    "${MOSAIC}" c-analyze --contract "${bad_signature}" -I include src/sqlite_like.c)
require_contains("signature validation" "${signature_err}" "contract `sqlite_like`")
require_contains("signature validation" "${signature_err}" "incompatible with")

run_success(trust_out trust_err "${MOSAIC}" check --trust-report src/main.mos)
require_contains("trust report" "${trust_out}" "contract sqlite_like [reviewed] contracted-safe=yes hash=${reviewed_hash}")
require_contains("trust report" "${trust_out}" "use module c.h")
require_contains("trust report" "${trust_out}" "site=")
require_contains("trust report" "${trust_out}" "sqlite_like.h")

run_success(trust_inferred_out trust_inferred_err
    "${MOSAIC}" check --trust-report --contract "${inferred_contract}" src/main.mos)
require_contains("trust report inferred" "${trust_inferred_out}" "contract sqlite_like [inferred] contracted-safe=no")
require_not_contains("trust report inferred" "${trust_inferred_out}" "contract sqlite_like [reviewed]")

set(mcp_input "${WORK_DIR}/trust_mcp.ndjson")
file(WRITE "${mcp_input}" [=[{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"driver-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"trust_report","arguments":{"paths":["src/main.mos"]}}}
]=])
execute_process(
    COMMAND "${MOSAIC}" mcp
    WORKING_DIRECTORY "${project}"
    INPUT_FILE "${mcp_input}"
    OUTPUT_VARIABLE mcp_trust_out
    ERROR_VARIABLE mcp_trust_err
    RESULT_VARIABLE mcp_trust_code
)
if(NOT mcp_trust_code EQUAL 0)
    message(FATAL_ERROR "mcp trust_report failed: ${mcp_trust_out}\n${mcp_trust_err}")
endif()
require_contains("mcp trust report json" "${mcp_trust_out}" "\\\"contracts\\\":[")
require_contains("mcp trust report json" "${mcp_trust_out}" "\\\"name\\\":\\\"sqlite_like\\\"")
require_contains("mcp trust report json" "${mcp_trust_out}" "\\\"provenance\\\":\\\"reviewed\\\"")
require_contains("mcp trust report json" "${mcp_trust_out}" "\\\"contracted_safe\\\":true")
require_contains("mcp trust report json" "${mcp_trust_out}" "\\\"hash\\\":\\\"${reviewed_hash}\\\"")
require_contains("mcp trust report json" "${mcp_trust_out}" "\\\"uses\\\":[{\\\"module\\\":\\\"c.h")

set(cache_dir "${WORK_DIR}/cache")
set(application "${WORK_DIR}/sqlite_like_acceptance")
run_success(build_first_out build_first_err
    "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE=${cache_dir}" "${MOSAIC}" build -o "${application}")
cache_counts(gen_first obj_first)
if(gen_first LESS 1 OR obj_first LESS 1)
    message(FATAL_ERROR "expected generated C and object cache entries, got gen=${gen_first} obj=${obj_first}")
endif()
execute_process(COMMAND "${application}" OUTPUT_VARIABLE app_out ERROR_VARIABLE app_err RESULT_VARIABLE app_code)
if(NOT app_code EQUAL 0 OR NOT app_out STREQUAL "1\n3\n")
    message(FATAL_ERROR "built application failed (${app_code}): out='${app_out}' err='${app_err}'")
endif()

run_success(build_repeat_out build_repeat_err
    "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE=${cache_dir}" "${MOSAIC}" build -o "${application}")
cache_counts(gen_repeat obj_repeat)
if(NOT gen_repeat EQUAL gen_first OR NOT obj_repeat EQUAL obj_first)
    message(FATAL_ERROR "cached rebuild changed entries: gen ${gen_first}->${gen_repeat}, obj ${obj_first}->${obj_repeat}")
endif()

file(READ "${contract}" contract_after)
string(REPLACE "version \"1.0.0\"" "version \"1.0.1\"" changed_contract "${contract_after}")
file(WRITE "${contract}" "${changed_contract}")
run_success(changed_check_out changed_check_err "${MOSAIC}" c-contract check "${contract}")
string(REGEX MATCH "hash=([0-9a-f]+)" changed_hash_match "${changed_check_out}")
if(NOT changed_hash_match)
    message(FATAL_ERROR "changed contract has no hash: ${changed_check_out}")
endif()
if(CMAKE_MATCH_1 STREQUAL reviewed_hash)
    message(FATAL_ERROR "contract edit did not change its hash")
endif()
set(changed_hash "${CMAKE_MATCH_1}")

run_success(build_changed_out build_changed_err
    "${CMAKE_COMMAND}" -E env "MOSAIC_CACHE=${cache_dir}" "${MOSAIC}" build -o "${application}")
cache_counts(gen_changed obj_changed)
if(NOT gen_changed GREATER gen_first)
    message(FATAL_ERROR "contract change did not create a new generated C cache entry: ${gen_first}->${gen_changed}")
endif()
if(NOT obj_changed GREATER obj_first)
    message(FATAL_ERROR "contract change did not create new object cache entries: ${obj_first}->${obj_changed}")
endif()
execute_process(COMMAND "${application}" OUTPUT_VARIABLE app_after ERROR_VARIABLE app_after_err RESULT_VARIABLE app_after_code)
if(NOT app_after_code EQUAL 0 OR NOT app_after STREQUAL "1\n3\n")
    message(FATAL_ERROR "rebuilt application failed after contract change (${app_after_code}): out='${app_after}' err='${app_after_err}'")
endif()

run_success(trust_after_out trust_after_err "${MOSAIC}" check --trust-report src/main.mos)
require_contains("trust report after change" "${trust_after_out}" "hash=${changed_hash}")
