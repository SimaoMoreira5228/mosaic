cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/lsp_support.cmake")

set(contract_uri "file://${WORK_DIR}/sqlite_like.mosc")
set(inferred_text [=[
contract sqlite_like {
    source "sqlite_like.h";
    provenance inferred;
    fn sqlite_like_close {
        arg(0): borrowed_exclusive_handle(sqlite_like);
        result: status_code;
        ensures(result == 0): closed(arg(0));
    }
}
]=])
set(duplicate_text [=[
contract sqlite_like {
    source "sqlite_like.h";
    provenance reviewed;
    constant A = 1;
    constant A = 2;
    fn sqlite_like_close {
        arg(0): borrowed_exclusive_handle(sqlite_like);
        result: status_code;
    }
}
]=])
set(reviewed_text [=[
contract sqlite_like {
    source "sqlite_like.h";
    provenance reviewed;
    reviewed_by "acceptance";
    fn sqlite_like_close {
        arg(0): borrowed_exclusive_handle(sqlite_like);
        result: status_code;
        ensures(result == 0): closed(arg(0));
    }
}
]=])

set(input "")
append_frame("${initialize}")
append_frame("${initialized}")
did_open_payload("${contract_uri}" "${inferred_text}" open_inferred)
append_frame("${open_inferred}")
diagnostic_payload(20 "${contract_uri}" inferred_pull)
code_action_payload(21 "${contract_uri}" 2 4 2 24 code_action)
did_change_payload("${contract_uri}" 2 "${duplicate_text}" change_duplicate)
diagnostic_payload(22 "${contract_uri}" duplicate_pull)
did_change_payload("${contract_uri}" 3 "${reviewed_text}" change_reviewed)
diagnostic_payload(23 "${contract_uri}" reviewed_pull)
foreach(payload IN ITEMS
    "${inferred_pull}"
    "${code_action}"
    "${change_duplicate}"
    "${duplicate_pull}"
    "${change_reviewed}"
    "${reviewed_pull}"
    "${shutdown}"
    "${exit_message}"
)
    append_frame("${payload}")
endforeach()
run_lsp("${input}" output)

expect_contains("${output}" "\"source\":\"mosaic-contract\"")
expect_contains("${output}" "\"code\":\"W-CONTRACT-UNREVIEWED\"")
expect_contains("${output}" "contract `sqlite_like` is inferred and not contracted-safe")
expect_contains("${output}" "\"provenance\":\"inferred\"")
expect_contains("${output}" "\"contracted_safe\":false")
expect_contains("${output}" "\"id\":21")
expect_contains("${output}" "\"title\":\"Mark contract `sqlite_like` as reviewed\"")
expect_contains("${output}" "\"newText\":\"provenance reviewed;\"")
expect_contains("${output}" "\"code\":\"E-CONTRACT-DUPLICATE\"")
expect_contains("${output}" "duplicate constant `A`")
expect_contains("${output}" "\"id\":23,\"result\":{\"kind\":\"full\",\"items\":[]}")
