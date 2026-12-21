cmake_minimum_required(VERSION 3.25)

set(codes
    E-CLEANUP-PENDING-MOVE
    E-OWN-UNCONSUMED
    E-OWN-JOIN
    E-TYPE-LINEAR
    E-TYPE-BOUND
    E-MOVE-USE
    E-TYPE-ARENA
    E-BORROW-CONFLICT
    E-TYPE-ARITY
    E-TYPE-MISMATCH
    E-TYPE-UNSAFE
    E-C-IMPORT
    E-FFI-FORMAT
    E-TYPE-EXPORT
    E-TYPE-REPR
    E-BITFIELD
    E-STATE
    E-MODULE-ATTR
    E-TYPE-ATTR
    E-CHECKFREE
)

foreach(code IN LISTS codes)
    execute_process(
        COMMAND "${MOSAIC}" explain "${code}"
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err
        RESULT_VARIABLE result
    )
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "explain ${code} failed: ${err}")
    endif()

    foreach(needle IN ITEMS "${code}" "Accepted:" "Rejected:")
        string(FIND "${out}" "${needle}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "explain ${code} output is missing '${needle}':\n${out}")
        endif()
    endforeach()
endforeach()

execute_process(
    COMMAND "${MOSAIC}" explain E-NOT-A-CODE
    OUTPUT_VARIABLE unknown_out
    ERROR_VARIABLE unknown_err
    RESULT_VARIABLE unknown_result
)
if(unknown_result EQUAL 0)
    message(FATAL_ERROR "explain accepted an unknown diagnostic code")
endif()

foreach(needle IN ITEMS "unknown diagnostic code" "E-TYPE-ARITY" "E-C-IMPORT")
    string(FIND "${unknown_err}" "${needle}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "unknown-code error is missing '${needle}':\n${unknown_err}")
    endif()
endforeach()
