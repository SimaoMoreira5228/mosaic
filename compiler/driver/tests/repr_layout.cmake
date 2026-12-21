cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC WORK_DIR GOLDEN)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "repr_layout.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")

file(WRITE "${WORK_DIR}/mosaic.toml" "[package]\nname = \"repr_layout_probe\"\n")
file(READ "${GOLDEN}" program)
file(WRITE "${WORK_DIR}/src/main.mos" "${program}")

execute_process(
    COMMAND "${MOSAIC}" run "${WORK_DIR}/src/main.mos"
    OUTPUT_VARIABLE interp_out
    ERROR_VARIABLE interp_err
    RESULT_VARIABLE interp_code
)
if(NOT interp_code EQUAL 0)
    message(FATAL_ERROR "the interpreter rejected the layout probe (${interp_code}): ${interp_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" build --c-profile extensions -o "${WORK_DIR}/repr_layout"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE build_out
    ERROR_VARIABLE build_err
    RESULT_VARIABLE build_code
)
if(NOT build_code EQUAL 0)
    message(FATAL_ERROR "the C backend rejected the layout probe (${build_code}): ${build_err}${build_out}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/repr_layout"
    OUTPUT_VARIABLE cgen_out
    ERROR_VARIABLE cgen_err
    RESULT_VARIABLE cgen_code
)
if(NOT cgen_code EQUAL 0)
    message(FATAL_ERROR "the generated C program exited with ${cgen_code}: ${cgen_err}")
endif()

if(NOT cgen_out STREQUAL interp_out)
    message(FATAL_ERROR "the C backend disagrees with the interpreter\n--- interpreter\n${interp_out}\n--- C\n${cgen_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" emit-c --c-profile extensions -o "${WORK_DIR}/repr_layout.c"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE emit_out
    ERROR_VARIABLE emit_err
    RESULT_VARIABLE emit_code
)
if(NOT emit_code EQUAL 0)
    message(FATAL_ERROR "emit-c failed (${emit_code}): ${emit_err}${emit_out}")
endif()

file(READ "${WORK_DIR}/repr_layout.c" generated)
foreach(needle
    "} __attribute__((packed));"
    "} __attribute__((packed, aligned(8)));"
    "} __attribute__((packed, aligned(2)));"
    "alignas(16) uint8_t f0;"
)
    string(FIND "${generated}" "${needle}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "generated C lacks `${needle}`:\n${generated}")
    endif()
endforeach()
