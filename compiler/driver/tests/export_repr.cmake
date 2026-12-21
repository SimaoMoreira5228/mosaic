cmake_minimum_required(VERSION 3.25)

foreach(required MOSAIC CC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "export_repr.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/src")

file(WRITE "${WORK_DIR}/src/lib.mos" [=[
module main;

@repr(C, packed)
pub struct Packed {
    tag: u8;
    wide: u64;
    half: u16;
}

@repr(C, align(16))
pub struct Aligned {
    tag: u8;
    wide: u64;
}

@repr(C, packed, align(8))
pub struct Mixed {
    tag: u8;
    half: u16;
}

@repr(C, packed, align(2))
pub struct Narrow {
    wide: u64;
    tag: u8;
}

@export("mosaic_packed_wide")
pub fn packed_wide(value: Packed) -> u64 {
    return value.wide;
}

@export("mosaic_packed_make")
pub fn packed_make(tag: u8, wide: u64, half: u16) -> Packed {
    return Packed { tag: tag, wide: wide, half: half };
}

@export("mosaic_aligned_sum")
pub fn aligned_sum(value: Aligned) -> u64 {
    return value.wide + (value.tag as u64);
}

@export("mosaic_aligned_make")
pub fn aligned_make(tag: u8, wide: u64) -> Aligned {
    return Aligned { tag: tag, wide: wide };
}

@export("mosaic_mixed_sum")
pub fn mixed_sum(value: Mixed) -> u32 {
    return (value.tag as u32) + (value.half as u32);
}

@export("mosaic_mixed_make")
pub fn mixed_make(tag: u8, half: u16) -> Mixed {
    return Mixed { tag: tag, half: half };
}

@export("mosaic_narrow_make")
pub fn narrow_make(wide: u64, tag: u8) -> Narrow {
    return Narrow { wide: wide, tag: tag };
}
]=])

execute_process(
    COMMAND "${MOSAIC}" emit-c --c-profile extensions --library "${WORK_DIR}/src/lib.mos" -o "${WORK_DIR}/lib.c"
    RESULT_VARIABLE emit_c_code
    ERROR_VARIABLE emit_c_err
)
if(NOT emit_c_code EQUAL 0)
    message(FATAL_ERROR "emit-c --library failed: ${emit_c_err}")
endif()

execute_process(
    COMMAND "${MOSAIC}" emit-header --c-profile extensions "${WORK_DIR}/src/lib.mos" -o "${WORK_DIR}/lib.h"
    RESULT_VARIABLE emit_h_code
    ERROR_VARIABLE emit_h_err
)
if(NOT emit_h_code EQUAL 0)
    message(FATAL_ERROR "emit-header failed: ${emit_h_err}")
endif()

file(READ "${WORK_DIR}/lib.h" header)
foreach(needle
    "typedef struct mosaic_Packed mosaic_Packed;"
    "struct mosaic_Packed {"
    "} __attribute__((packed));"
    "alignas(16) uint8_t tag;"
    "} __attribute__((packed, aligned(8)));"
    "} __attribute__((packed, aligned(2)));"
    "static_assert(sizeof(mosaic_Packed) == 11,"
    "static_assert(alignof(mosaic_Packed) == 1,"
    "static_assert(sizeof(mosaic_Aligned) == 16,"
    "static_assert(alignof(mosaic_Aligned) == 16,"
    "static_assert(sizeof(mosaic_Mixed) == 8,"
    "static_assert(alignof(mosaic_Mixed) == 8,"
    "static_assert(sizeof(mosaic_Narrow) == 10,"
    "static_assert(alignof(mosaic_Narrow) == 2,"
    "mosaic_Packed mosaic_packed_make(uint8_t, uint64_t, uint16_t);"
    "mosaic_Aligned mosaic_aligned_make(uint8_t, uint64_t);"
    "mosaic_Mixed mosaic_mixed_make(uint8_t, uint16_t);"
    "mosaic_Narrow mosaic_narrow_make(uint64_t, uint8_t);"
)
    string(FIND "${header}" "${needle}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "emit-header output lacks `${needle}`:\n${header}")
    endif()
endforeach()

file(WRITE "${WORK_DIR}/consumer.c" [=[
#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "lib.h"

int main(void) {
    if (sizeof(mosaic_Packed) != 11 || alignof(mosaic_Packed) != 1) {
        return 1;
    }
    if (offsetof(mosaic_Packed, tag) != 0 || offsetof(mosaic_Packed, wide) != 1 ||
        offsetof(mosaic_Packed, half) != 9) {
        return 2;
    }
    if (sizeof(mosaic_Aligned) != 16 || alignof(mosaic_Aligned) != 16) {
        return 3;
    }
    if (offsetof(mosaic_Aligned, tag) != 0 || offsetof(mosaic_Aligned, wide) != 8) {
        return 4;
    }
    if (sizeof(mosaic_Mixed) != 8 || alignof(mosaic_Mixed) != 8) {
        return 5;
    }
    if (offsetof(mosaic_Mixed, tag) != 0 || offsetof(mosaic_Mixed, half) != 1) {
        return 6;
    }

    mosaic_Packed packed = mosaic_packed_make(7, UINT64_C(0x1122334455667788), 9);
    if (packed.tag != 7 || packed.wide != UINT64_C(0x1122334455667788) || packed.half != 9) {
        return 7;
    }
    if (mosaic_packed_wide(packed) != UINT64_C(0x1122334455667788)) {
        return 8;
    }

    mosaic_Aligned aligned = mosaic_aligned_make(3, 5);
    if (aligned.tag != 3 || aligned.wide != 5) {
        return 9;
    }
    if (mosaic_aligned_sum(aligned) != 8) {
        return 10;
    }

    mosaic_Mixed mixed = mosaic_mixed_make(1, 2);
    if (mixed.tag != 1 || mixed.half != 2) {
        return 11;
    }
    if (mosaic_mixed_sum(mixed) != 3) {
        return 12;
    }

    if (sizeof(mosaic_Narrow) != 10 || alignof(mosaic_Narrow) != 2) {
        return 13;
    }
    if (offsetof(mosaic_Narrow, wide) != 0 || offsetof(mosaic_Narrow, tag) != 8) {
        return 14;
    }

    mosaic_Narrow narrow = mosaic_narrow_make(UINT64_C(11), 12);
    if (narrow.wide != 11 || narrow.tag != 12) {
        return 15;
    }

    printf("ok\n");
    return 0;
}
]=])

execute_process(
    COMMAND "${CC}" -std=c11 -Wall -Wextra -Werror -pedantic
        "${WORK_DIR}/lib.c" "${WORK_DIR}/consumer.c" -o "${WORK_DIR}/consumer"
    RESULT_VARIABLE cc_code
    ERROR_VARIABLE cc_err
)
if(NOT cc_code EQUAL 0)
    message(FATAL_ERROR "the C consumer did not compile: ${cc_err}")
endif()

execute_process(
    COMMAND "${WORK_DIR}/consumer"
    OUTPUT_VARIABLE run_out
    RESULT_VARIABLE run_code
)
if(NOT run_code EQUAL 0)
    message(FATAL_ERROR "the C consumer exited with ${run_code}")
endif()
if(NOT run_out STREQUAL "ok\n")
    message(FATAL_ERROR "the C consumer printed '${run_out}', expected 'ok\\n'")
endif()
