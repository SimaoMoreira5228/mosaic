cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR CC)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "c_macro_functions.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"macro_functions\"\n\n[c.native]\nheaders = [\"functions.h\"]\ninclude_dirs = [\".\"]\nstandard = \"c11\"\n")
file(WRITE "${WORK_DIR}/functions.h" "#define INC(x) ((x) + 1)\n#define MIN(a, b) ((a) < (b))\n#define SEL(c, a, b) ((c) ? (a) : (b))\n#define SQUARE(x) ((x) * (x))\n#define CALL(f, x) ((f)(x))\n")
file(WRITE "${WORK_DIR}/program.mos" "module macro_functions;\n\nimport c \"functions.h\" as native;\n\nfn main() {\n    print(native.INC(41));\n    print(native.MIN(3, 7));\n    print(native.SEL(1, 7, 9));\n    print(native.SEL(0, 7, 9));\n}\n")
file(WRITE "${WORK_DIR}/missing_square.mos" "module missing_square;\n\nimport c \"functions.h\" as native;\n\nfn main() {\n    print(native.SQUARE(3));\n}\n")
file(WRITE "${WORK_DIR}/missing_call.mos" "module missing_call;\n\nimport c \"functions.h\" as native;\n\nfn main() {\n    print(native.CALL(native.INC, 3));\n}\n")

set(expected_out "42\ntrue\n7\n9\n")

execute_process(
    COMMAND "${MOSAIC}" run program.mos
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE interpreted_out
    ERROR_VARIABLE interpreted_err
    RESULT_VARIABLE interpreted_code
)
if(NOT interpreted_code EQUAL 0)
    message(FATAL_ERROR "interpreter run failed: ${interpreted_err}")
endif()
if(NOT interpreted_out STREQUAL expected_out)
    message(FATAL_ERROR "interpreter output differs\n--- expected\n${expected_out}\n--- actual\n${interpreted_out}")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env MOSAIC_CACHE=off
        "${MOSAIC}" run --via-c --cc "${CC}" --cflag -Wall --cflag -Wextra --cflag -Werror program.mos
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE generated_out
    ERROR_VARIABLE generated_err
    RESULT_VARIABLE generated_code
)
if(NOT generated_code EQUAL 0)
    message(FATAL_ERROR "generated C run failed: ${generated_err}")
endif()
if(NOT generated_out STREQUAL expected_out)
    message(FATAL_ERROR "generated C output differs\n--- expected\n${expected_out}\n--- actual\n${generated_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" c-import inspect native
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE inspect_out
    ERROR_VARIABLE inspect_err
    RESULT_VARIABLE inspect_code
)
if(NOT inspect_code EQUAL 0)
    message(FATAL_ERROR "c-import inspect failed: ${inspect_err}")
endif()
if(NOT inspect_out MATCHES "pub fn INC\\(x: i64\\) -> i64")
    message(FATAL_ERROR "INC was not translated: ${inspect_out}")
endif()
if(NOT inspect_out MATCHES "pub fn MIN\\(a: i64, b: i64\\) -> bool")
    message(FATAL_ERROR "MIN was not translated: ${inspect_out}")
endif()
if(NOT inspect_out MATCHES "pub fn SEL\\(c: i64, a: i64, b: i64\\) -> i64")
    message(FATAL_ERROR "SEL was not translated: ${inspect_out}")
endif()
if(NOT inspect_out MATCHES "return \\(x \\+ 1\\);")
    message(FATAL_ERROR "INC body was not translated: ${inspect_out}")
endif()
if(NOT inspect_out MATCHES "\\(if \\(c != 0\\)")
    message(FATAL_ERROR "SEL body was not translated: ${inspect_out}")
endif()
foreach(skipped IN ITEMS SQUARE CALL)
    string(FIND "${inspect_out}" "${skipped}" skipped_at)
    if(NOT skipped_at EQUAL -1)
        message(FATAL_ERROR "${skipped} was emitted: ${inspect_out}")
    endif()
endforeach()

foreach(skipped IN ITEMS square call)
    execute_process(
        COMMAND "${MOSAIC}" check missing_${skipped}.mos
        WORKING_DIRECTORY "${WORK_DIR}"
        OUTPUT_VARIABLE missing_out
        ERROR_VARIABLE missing_err
        RESULT_VARIABLE missing_code
    )
    if(missing_code EQUAL 0)
        message(FATAL_ERROR "check accepted a reference to ${skipped}: ${missing_out}")
    endif()
    if(NOT missing_err MATCHES "E-RESOLVE-UNRESOLVED")
        message(FATAL_ERROR "reference to ${skipped} failed without an unresolved-name error: ${missing_err}")
    endif()
endforeach()
