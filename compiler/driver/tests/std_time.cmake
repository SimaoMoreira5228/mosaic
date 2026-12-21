cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR CC_LIST)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "std_time.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"std_time\"\n")
file(WRITE "${WORK_DIR}/program.mos" "module std_time;\n\nimport std.time;\n\nfn main() {\n    print(time.now_seconds() > 0);\n    print(time.clocks_per_second() > 0);\n    print(time.clock_ticks() >= 0);\n    print(time.since(time.now_seconds() - 5) >= 0);\n}\n")

set(expected_out "true\ntrue\ntrue\ntrue\n")

string(REPLACE "," ";" compilers "${CC_LIST}")
foreach(compiler IN LISTS compilers)
    foreach(optimization IN ITEMS -O0 -O2)
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env MOSAIC_CACHE=off
                "${MOSAIC}" run --via-c --cc "${compiler}" --cflag "${optimization}" program.mos
            WORKING_DIRECTORY "${WORK_DIR}"
            OUTPUT_VARIABLE actual_out
            ERROR_VARIABLE actual_err
            RESULT_VARIABLE actual_code
        )
        if(NOT actual_code EQUAL 0)
            message(FATAL_ERROR "${compiler} ${optimization} run failed: ${actual_err}")
        endif()
        if(NOT actual_out STREQUAL expected_out)
            message(FATAL_ERROR "${compiler} ${optimization} output differs\n--- expected\n${expected_out}\n--- actual\n${actual_out}")
        endif()
    endforeach()
endforeach()
