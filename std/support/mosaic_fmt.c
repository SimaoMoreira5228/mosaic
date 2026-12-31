#include "mosaic_fmt.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fmt_append(char* out, size_t capacity, size_t* length, const char* text, size_t count) {
    if (*length + count >= capacity) {
        return 0;
    }
    memcpy(out + *length, text, count);
    *length += count;
    return 1;
}

static int fmt_append_byte(char* out, size_t capacity, size_t* length, char byte) {
    return fmt_append(out, capacity, length, &byte, 1);
}

static int fmt_shortest(double value, int single, char* digits, int* exponent) {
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

static size_t fmt_float(double value, int single, char* out) {
    const size_t capacity = 64;
    char digits[24];
    char buffer[64];
    size_t length = 0;
    int exponent = 0;
    int count;
    int scientific_length;
    int fixed_length;
    int exponent_digits;
    int i;
    if (isnan(value)) {
        return fmt_append(out, capacity, &length, "nan", 3) ? length : 0;
    }
    if (signbit(value) != 0) {
        if (!fmt_append_byte(out, capacity, &length, '-')) {
            return 0;
        }
        value = -value;
    }
    if (isinf(value)) {
        return fmt_append(out, capacity, &length, "inf", 3) ? length : 0;
    }
    if (value == 0.0) {
        return fmt_append(out, capacity, &length, "0.0", 3) ? length : 0;
    }
    count = fmt_shortest(value, single, digits, &exponent);
    exponent_digits = (exponent >= 100 || exponent <= -100) ? 3 : 2;
    scientific_length = count + (count > 1 ? 1 : 0) + 2 + exponent_digits;
    if (exponent >= 0) {
        fixed_length = count <= exponent + 1 ? exponent + 1 : count + 1;
    } else {
        fixed_length = 2 + (-exponent - 1) + count;
    }
    if (fixed_length > scientific_length) {
        if (!fmt_append_byte(out, capacity, &length, digits[0])) {
            return 0;
        }
        if (count > 1) {
            if (!fmt_append_byte(out, capacity, &length, '.') ||
                !fmt_append(out, capacity, &length, digits + 1, (size_t)(count - 1))) {
                return 0;
            }
        }
        snprintf(
            buffer,
            sizeof buffer,
            "e%c%0*d",
            exponent < 0 ? '-' : '+',
            exponent_digits,
            exponent < 0 ? -exponent : exponent
        );
        return fmt_append(out, capacity, &length, buffer, strlen(buffer)) ? length : 0;
    }
    if (exponent >= 0 && count <= exponent + 1) {
        snprintf(buffer, sizeof buffer, "%.0f", value);
        if (!fmt_append(out, capacity, &length, buffer, strlen(buffer)) ||
            !fmt_append(out, capacity, &length, ".0", 2)) {
            return 0;
        }
        return length;
    }
    if (exponent >= 0) {
        if (!fmt_append(out, capacity, &length, digits, (size_t)(exponent + 1)) ||
            !fmt_append_byte(out, capacity, &length, '.') ||
            !fmt_append(
                out,
                capacity,
                &length,
                digits + exponent + 1,
                (size_t)(count - exponent - 1)
            )) {
            return 0;
        }
        return length;
    }
    if (!fmt_append(out, capacity, &length, "0.", 2)) {
        return 0;
    }
    for (i = 0; i < -exponent - 1; i++) {
        if (!fmt_append_byte(out, capacity, &length, '0')) {
            return 0;
        }
    }
    return fmt_append(out, capacity, &length, digits, (size_t)count) ? length : 0;
}

int mosaic_fmt_f64(double value, char* out) {
    return (int)fmt_float(value, 0, out);
}

int mosaic_fmt_f32(float value, char* out) {
    return (int)fmt_float((double)value, 1, out);
}
