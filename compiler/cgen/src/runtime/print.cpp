#include "runtime/runtime.hpp"

namespace mosaic::cgen {

std::string_view runtime_print() {
    return R"MOSAIC(
void mo_print_sep(void) {
    fputc(' ', mo_output());
}

void mo_print_end(void) {
    fputc('\n', mo_output());
}

void mo_print_bool(uint8_t value) {
    fputs(value != 0 ? "true" : "false", mo_output());
}

void mo_print_i64(int64_t value) {
    fprintf(mo_output(), "%" PRId64, value);
}

void mo_print_u64(uint64_t value) {
    fprintf(mo_output(), "%" PRIu64, value);
}

void mo_print_str(mo_str value) {
    if (value.len != 0) {
        fwrite(value.ptr, 1, (size_t)value.len, mo_output());
    }
}

void mo_print_char(uint32_t scalar) {
    if (scalar < 0x80) {
        fputc((int)scalar, mo_output());
    } else if (scalar < 0x800) {
        fputc((int)(0xC0 | (scalar >> 6)), mo_output());
        fputc((int)(0x80 | (scalar & 0x3F)), mo_output());
    } else if (scalar < 0x10000) {
        fputc((int)(0xE0 | (scalar >> 12)), mo_output());
        fputc((int)(0x80 | ((scalar >> 6) & 0x3F)), mo_output());
        fputc((int)(0x80 | (scalar & 0x3F)), mo_output());
    } else {
        fputc((int)(0xF0 | (scalar >> 18)), mo_output());
        fputc((int)(0x80 | ((scalar >> 12) & 0x3F)), mo_output());
        fputc((int)(0x80 | ((scalar >> 6) & 0x3F)), mo_output());
        fputc((int)(0x80 | (scalar & 0x3F)), mo_output());
    }
}

static int mo_shortest(double value, int single, char* digits, int* exponent) {
    char text[48];
    int count;
    int i;
    for (count = 1; count <= 17; count++) {
        int same;
        snprintf(text, sizeof text, "%.*e", count - 1, value);
        same = single ? strtof(text, NULL) == (float)value : strtod(text, NULL) == value;
        if (same) {
            break;
        }
    }
    if (count > 17) {
        count = 17;
    }
    digits[0] = text[0];
    for (i = 1; i < count; i++) {
        digits[i] = text[i + 1];
    }
    *exponent = atoi(strchr(text, 'e') + 1);
    return count;
}

static void mo_print_exact(double value) {
    uint64_t bits;
    uint32_t limbs[4] = {0, 0, 0, 0};
    uint64_t mantissa;
    int shift;
    int i;
    int top = 3;
    if (value < 18446744073709551616.0) {
        fprintf(mo_output(), "%" PRIu64, (uint64_t)value);
        return;
    }
    memcpy(&bits, &value, sizeof bits);
    mantissa = (bits & 0xFFFFFFFFFFFFFULL) | 0x10000000000000ULL;
    shift = (int)((bits >> 52) & 0x7FF) - 1075;
    limbs[0] = (uint32_t)(mantissa % 1000000000U);
    limbs[1] = (uint32_t)(mantissa / 1000000000U);
    while (shift-- > 0) {
        uint32_t carry = 0;
        for (i = 0; i < 4; i++) {
            uint64_t cell = (uint64_t)limbs[i] * 2 + carry;
            limbs[i] = (uint32_t)(cell % 1000000000U);
            carry = (uint32_t)(cell / 1000000000U);
        }
    }
    while (top > 0 && limbs[top] == 0) {
        top--;
    }
    fprintf(mo_output(), "%" PRIu32, limbs[top]);
    for (i = top - 1; i >= 0; i--) {
        fprintf(mo_output(), "%09" PRIu32, limbs[i]);
    }
}

static void mo_print_float(double value, int single) {
    char digits[24];
    int exponent = 0;
    int count;
    int scientific_length;
    int fixed_length;
    int exponent_digits;
    int i;
    int negative = signbit(value) != 0;
    if (isnan(value)) {
        fputs("nan", mo_output());
        return;
    }
    if (negative) {
        fputc('-', mo_output());
        value = -value;
    }
    if (isinf(value)) {
        fputs("inf", mo_output());
        return;
    }
    if (value == 0.0) {
        fputs("0.0", mo_output());
        return;
    }
    count = mo_shortest(value, single, digits, &exponent);
    exponent_digits = (exponent >= 100 || exponent <= -100) ? 3 : 2;
    scientific_length = count + (count > 1 ? 1 : 0) + 2 + exponent_digits;
    if (exponent >= 0) {
        fixed_length = count <= exponent + 1 ? exponent + 1 : count + 1;
    } else {
        fixed_length = 2 + (-exponent - 1) + count;
    }
    if (fixed_length > scientific_length) {
        fputc(digits[0], mo_output());
        if (count > 1) {
            fputc('.', mo_output());
            fwrite(digits + 1, 1, (size_t)(count - 1), mo_output());
        }
        fprintf(mo_output(), "e%c%0*d", exponent < 0 ? '-' : '+', exponent_digits, exponent < 0 ? -exponent : exponent);
        return;
    }
    if (exponent >= 0 && count <= exponent + 1) {
        mo_print_exact(value);
        fputs(".0", mo_output());
        return;
    }
    if (exponent >= 0) {
        fwrite(digits, 1, (size_t)(exponent + 1), mo_output());
        fputc('.', mo_output());
        fwrite(digits + exponent + 1, 1, (size_t)(count - exponent - 1), mo_output());
        return;
    }
    fputs("0.", mo_output());
    for (i = 0; i < -exponent - 1; i++) {
        fputc('0', mo_output());
    }
    fwrite(digits, 1, (size_t)count, mo_output());
}

void mo_print_f64(double value) {
    mo_print_float(value, 0);
}

void mo_print_f32(float value) {
    mo_print_float((double)value, 1);
}

)MOSAIC";
}

std::string_view runtime_print_decls() {
    return R"MOSAIC(void mo_print_sep(void);
void mo_print_end(void);
void mo_print_bool(uint8_t value);
void mo_print_i64(int64_t value);
void mo_print_u64(uint64_t value);
void mo_print_str(mo_str value);
void mo_print_char(uint32_t scalar);
void mo_print_f64(double value);
void mo_print_f32(float value);

)MOSAIC";
}

}
