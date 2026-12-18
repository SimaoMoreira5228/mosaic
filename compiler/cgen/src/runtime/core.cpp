#include "runtime/runtime.hpp"

namespace mosaic::cgen {

std::string_view runtime_prelude() {
    return R"MOSAIC(#include <inttypes.h>
#include <math.h>
#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef MO_RT
#define MO_RT
#endif

typedef uint8_t mo_unit;

typedef struct mo_str {
    uint8_t* ptr;
    uint64_t len;
} mo_str;

typedef mo_str mo_bytes;

typedef struct mo_loc {
    const char* file;
    uint32_t line;
    uint32_t col;
    const char* fn;
} mo_loc;

)MOSAIC";
}

std::string_view runtime_core() {
    return R"MOSAIC(
static const char* mo_reason = NULL;
uint32_t mo_last_loc = 0;
FILE* mo_stream = NULL;

static FILE* mo_output(void) {
    return mo_stream != NULL ? mo_stream : stdout;
}

static uint8_t* mo_early_flag = NULL;
static void* mo_early_slot = NULL;

void mo_early_set(void) {
    if (mo_early_flag != NULL) {
        *mo_early_flag = 1;
    }
}

int mo_early_pending(void) {
    return mo_early_flag != NULL && *mo_early_flag != 0;
}

void* mo_early_slot_value(void) {
    return mo_early_slot;
}

void mo_early_enter(uint8_t* flag, void* slot, uint8_t** previous_flag, void** previous_slot) {
    *previous_flag = mo_early_flag;
    *previous_slot = mo_early_slot;
    mo_early_flag = flag;
    mo_early_slot = slot;
    *flag = 0;
}

void mo_early_leave(uint8_t** previous_flag, void** previous_slot) {
    mo_early_flag = *previous_flag;
    mo_early_slot = *previous_slot;
}

void mo_where(uint32_t loc) {
    const mo_loc* at = &mo_locs[loc];
    fprintf(stderr, "  --> %s:%u:%u (in %s)\n", at->file, (unsigned)at->line, (unsigned)at->col, at->fn);
}

void (*mo_trap_handler)(mo_str, mo_str, mo_str, uint32_t) = NULL;
static int mo_in_trap = 0;

void mo_trap_reset(void) {
    mo_in_trap = 0;
    mo_reason = NULL;
}

MO_NORETURN void mo_trap(const char* name, const char* message, uint32_t loc) {
    if (mo_trap_handler != NULL && !mo_in_trap) {
        const char* text = mo_reason != NULL ? mo_reason : message;
        const mo_loc* at = &mo_locs[loc];
        mo_str kind = { (uint8_t*)name, (uint64_t)strlen(name) };
        mo_str body = { (uint8_t*)text, (uint64_t)strlen(text) };
        mo_str file = { (uint8_t*)at->file, (uint64_t)strlen(at->file) };

        mo_in_trap = 1;
        mo_trap_handler(kind, body, file, at->line);
        mo_in_trap = 0;
        fflush(stdout);
        fprintf(stderr, "trap handler returned\n");
        exit(134);
    }

    fflush(stdout);
    fprintf(stderr, "trap[%s]: %s\n", name, mo_reason != NULL ? mo_reason : message);
    mo_where(loc);
    exit(134);
}

MO_NORETURN void mo_fault(const char* code, const char* message, uint32_t loc) {
    fflush(stdout);
    fprintf(stderr, "error[%s]: %s\n", code, message);
    mo_where(loc);
    exit(70);
}

MO_RT void mo_chk_ix(uint64_t index, uint64_t length, uint32_t loc) {
    if (index >= length) {
        mo_trap("bounds_check", "index out of bounds", loc);
    }
}

MO_RT void mo_chk_nn(const void* pointer, uint32_t loc) {
    if (pointer == NULL) {
        mo_trap("null_deref", "dereference of a null pointer", loc);
    }
}

MO_RT void mo_chk_slice(uint64_t low, uint64_t high, uint64_t length, uint32_t loc) {
    if (low > high || high > length) {
        mo_trap("slice_range", "slice range out of bounds", loc);
    }
}

MO_RT void mo_chk_str(const uint8_t* bytes, uint64_t low, uint64_t high, uint64_t length, uint32_t loc) {
    mo_chk_slice(low, high, length, loc);
    if ((low < length && (bytes[low] & 0xC0) == 0x80) || (high < length && (bytes[high] & 0xC0) == 0x80)) {
        mo_trap("slice_range", "slice range out of bounds", loc);
    }
}

MO_RT uint32_t mo_char(uint64_t value, uint32_t loc) {
    if (value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) {
        mo_reason = "integer is not a valid Unicode scalar value";
        mo_trap("cast_range", "cast out of range for the target type", loc);
    }
    return (uint32_t)value;
}

MO_RT int mo_str_eq(mo_str a, mo_str b) {
    return a.len == b.len && (a.len == 0 || memcmp(a.ptr, b.ptr, (size_t)a.len) == 0);
}

MO_RT int mo_str_cmp(mo_str a, mo_str b) {
    uint64_t common = a.len < b.len ? a.len : b.len;
    int order = common == 0 ? 0 : memcmp(a.ptr, b.ptr, (size_t)common);
    if (order != 0) {
        return order < 0 ? -1 : 1;
    }
    if (a.len == b.len) {
        return 0;
    }
    return a.len < b.len ? -1 : 1;
}

)MOSAIC";
}

std::string_view runtime_decls() {
    return R"MOSAIC(extern uint32_t mo_last_loc;
extern FILE* mo_stream;
extern void (*mo_trap_handler)(mo_str, mo_str, mo_str, uint32_t);
void mo_trap_reset(void);

void mo_early_set(void);
int mo_early_pending(void);
void* mo_early_slot_value(void);
void mo_early_enter(uint8_t* flag, void* slot, uint8_t** previous_flag, void** previous_slot);
void mo_early_leave(uint8_t** previous_flag, void** previous_slot);
MO_NORETURN void mo_trap(const char* name, const char* message, uint32_t loc);
MO_NORETURN void mo_fault(const char* code, const char* message, uint32_t loc);
MO_RT void mo_chk_ix(uint64_t index, uint64_t length, uint32_t loc);
MO_RT void mo_chk_nn(const void* pointer, uint32_t loc);
MO_RT void mo_chk_slice(uint64_t low, uint64_t high, uint64_t length, uint32_t loc);
MO_RT void mo_chk_str(const uint8_t* bytes, uint64_t low, uint64_t high, uint64_t length, uint32_t loc);
MO_RT uint32_t mo_char(uint64_t value, uint32_t loc);
MO_RT int mo_str_eq(mo_str a, mo_str b);
MO_RT int mo_str_cmp(mo_str a, mo_str b);

)MOSAIC";
}

}
