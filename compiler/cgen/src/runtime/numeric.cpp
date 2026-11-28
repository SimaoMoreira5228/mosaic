#include <array>
#include <string_view>

#include "runtime/runtime.hpp"

namespace mosaic::cgen {

namespace {

constexpr std::string_view macros = R"MOSAIC(
MO_RT double mo_trunc(double value) {
    if (value >= 4503599627370496.0 || value <= -4503599627370496.0) {
        return value;
    }
    return (double)(int64_t)value;
}

MO_RT int64_t mo_amount(uint64_t value) {
    return value > (uint64_t)INT64_MAX ? -1 : (int64_t)value;
}

#define MO_SIGNED_COMMON(S, T, UT, MINV, MAXV, LIM) \
MO_RT T mo_wrap_##S(uint64_t u) { \
    UT v = (UT)u; \
    if (v <= (UT)(MAXV)) { \
        return (T)v; \
    } \
    return (T)(-(T)(UT)(~v) - 1); \
} \
MO_RT int mo_div_##S(T a, T b, T* r) { \
    if (b == 0) { \
        mo_reason = "attempt to divide by zero"; \
        return 0; \
    } \
    if (b == -1) { \
        if (a == (MINV)) { \
            mo_reason = "attempt to divide with overflow"; \
            return 0; \
        } \
        *r = (T)(-a); \
        return 1; \
    } \
    *r = (T)(a / b); \
    return 1; \
} \
MO_RT int mo_rem_##S(T a, T b, T* r) { \
    if (b == 0) { \
        mo_reason = "attempt to calculate the remainder with a divisor of zero"; \
        return 0; \
    } \
    if (b == -1) { \
        if (a == (MINV)) { \
            mo_reason = "attempt to calculate the remainder with overflow"; \
            return 0; \
        } \
        *r = 0; \
        return 1; \
    } \
    *r = (T)(a % b); \
    return 1; \
} \
MO_RT int mo_neg_##S(T a, T* r) { \
    if (a == (MINV)) { \
        mo_reason = "attempt to negate with overflow"; \
        return 0; \
    } \
    *r = (T)(-a); \
    return 1; \
} \
MO_RT int mo_shl_##S(T a, int64_t n, T* r) { \
    if (n < 0 || n >= (int64_t)(sizeof(T) * 8)) { \
        mo_reason = "attempt to shift left with overflow"; \
        return 0; \
    } \
    *r = mo_wrap_##S(((uint64_t)(int64_t)a) << n); \
    return 1; \
} \
MO_RT int mo_shr_##S(T a, int64_t n, T* r) { \
    if (n < 0 || n >= (int64_t)(sizeof(T) * 8)) { \
        mo_reason = "attempt to shift right with overflow"; \
        return 0; \
    } \
    *r = (T)(a >= 0 ? (a >> n) : ~((~a) >> n)); \
    return 1; \
} \
MO_RT int mo_f2i_##S(double v, T* r) { \
    double t; \
    if (isnan(v)) { \
        mo_reason = "float value does not fit in the target integer type"; \
        return 0; \
    } \
    t = mo_trunc(v); \
    if (!(t >= -(LIM) && t < (LIM))) { \
        mo_reason = "float value does not fit in the target integer type"; \
        return 0; \
    } \
    *r = (T)(int64_t)t; \
    return 1; \
}

#define MO_SIGNED_NARROW(S, T, MINV, MAXV) \
MO_RT int mo_add_##S(T a, T b, T* r) { \
    int64_t v = (int64_t)a + (int64_t)b; \
    if (v < (MINV) || v > (MAXV)) { \
        mo_reason = "attempt to add with overflow"; \
        return 0; \
    } \
    *r = (T)v; \
    return 1; \
} \
MO_RT int mo_sub_##S(T a, T b, T* r) { \
    int64_t v = (int64_t)a - (int64_t)b; \
    if (v < (MINV) || v > (MAXV)) { \
        mo_reason = "attempt to subtract with overflow"; \
        return 0; \
    } \
    *r = (T)v; \
    return 1; \
} \
MO_RT int mo_mul_##S(T a, T b, T* r) { \
    int64_t v = (int64_t)a * (int64_t)b; \
    if (v < (MINV) || v > (MAXV)) { \
        mo_reason = "attempt to multiply with overflow"; \
        return 0; \
    } \
    *r = (T)v; \
    return 1; \
}

#define MO_UNSIGNED_COMMON(S, T, LIM) \
MO_RT T mo_wrap_##S(uint64_t u) { \
    return (T)u; \
} \
MO_RT int mo_div_##S(T a, T b, T* r) { \
    if (b == 0) { \
        mo_reason = "attempt to divide by zero"; \
        return 0; \
    } \
    *r = (T)(a / b); \
    return 1; \
} \
MO_RT int mo_rem_##S(T a, T b, T* r) { \
    if (b == 0) { \
        mo_reason = "attempt to calculate the remainder with a divisor of zero"; \
        return 0; \
    } \
    *r = (T)(a % b); \
    return 1; \
} \
MO_RT int mo_neg_##S(T a, T* r) { \
    if (a != 0) { \
        mo_reason = "attempt to negate with overflow"; \
        return 0; \
    } \
    *r = 0; \
    return 1; \
} \
MO_RT int mo_shl_##S(T a, int64_t n, T* r) { \
    if (n < 0 || n >= (int64_t)(sizeof(T) * 8)) { \
        mo_reason = "attempt to shift left with overflow"; \
        return 0; \
    } \
    *r = (T)(((uint64_t)a) << n); \
    return 1; \
} \
MO_RT int mo_shr_##S(T a, int64_t n, T* r) { \
    if (n < 0 || n >= (int64_t)(sizeof(T) * 8)) { \
        mo_reason = "attempt to shift right with overflow"; \
        return 0; \
    } \
    *r = (T)(((uint64_t)a) >> n); \
    return 1; \
} \
MO_RT int mo_f2i_##S(double v, T* r) { \
    double t; \
    if (isnan(v)) { \
        mo_reason = "float value does not fit in the target integer type"; \
        return 0; \
    } \
    t = mo_trunc(v); \
    if (!(t >= 0.0 && t < (LIM))) { \
        mo_reason = "float value does not fit in the target integer type"; \
        return 0; \
    } \
    *r = (T)(uint64_t)t; \
    return 1; \
}

#define MO_UNSIGNED_NARROW(S, T, MAXV) \
MO_RT int mo_add_##S(T a, T b, T* r) { \
    uint64_t v = (uint64_t)a + (uint64_t)b; \
    if (v > (MAXV)) { \
        mo_reason = "attempt to add with overflow"; \
        return 0; \
    } \
    *r = (T)v; \
    return 1; \
} \
MO_RT int mo_sub_##S(T a, T b, T* r) { \
    if (b > a) { \
        mo_reason = "attempt to subtract with overflow"; \
        return 0; \
    } \
    *r = (T)(a - b); \
    return 1; \
} \
MO_RT int mo_mul_##S(T a, T b, T* r) { \
    uint64_t v = (uint64_t)a * (uint64_t)b; \
    if (v > (MAXV)) { \
        mo_reason = "attempt to multiply with overflow"; \
        return 0; \
    } \
    *r = (T)v; \
    return 1; \
}

)MOSAIC";

constexpr std::string_view signed_wide = R"MOSAIC(
MO_RT int mo_add_i64(int64_t a, int64_t b, int64_t* r) {
    if ((b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b)) {
        mo_reason = "attempt to add with overflow";
        return 0;
    }
    *r = a + b;
    return 1;
}

MO_RT int mo_sub_i64(int64_t a, int64_t b, int64_t* r) {
    if ((b < 0 && a > INT64_MAX + b) || (b > 0 && a < INT64_MIN + b)) {
        mo_reason = "attempt to subtract with overflow";
        return 0;
    }
    *r = a - b;
    return 1;
}

MO_RT int mo_mul_i64(int64_t a, int64_t b, int64_t* r) {
    int bad = 0;
    if (a > 0) {
        bad = b > 0 ? a > INT64_MAX / b : b < INT64_MIN / a;
    } else if (b > 0) {
        bad = a < INT64_MIN / b;
    } else {
        bad = a != 0 && b < INT64_MAX / a;
    }
    if (bad) {
        mo_reason = "attempt to multiply with overflow";
        return 0;
    }
    *r = a * b;
    return 1;
}

)MOSAIC";

constexpr std::string_view unsigned_wide = R"MOSAIC(
MO_RT int mo_add_u64(uint64_t a, uint64_t b, uint64_t* r) {
    uint64_t v = a + b;
    if (v < a) {
        mo_reason = "attempt to add with overflow";
        return 0;
    }
    *r = v;
    return 1;
}

MO_RT int mo_sub_u64(uint64_t a, uint64_t b, uint64_t* r) {
    if (b > a) {
        mo_reason = "attempt to subtract with overflow";
        return 0;
    }
    *r = a - b;
    return 1;
}

MO_RT int mo_mul_u64(uint64_t a, uint64_t b, uint64_t* r) {
    if (a != 0 && b > UINT64_MAX / a) {
        mo_reason = "attempt to multiply with overflow";
        return 0;
    }
    *r = a * b;
    return 1;
}

)MOSAIC";

constexpr std::array<std::string_view, 8> groups = {
    "MO_UNSIGNED_COMMON(u8, uint8_t, 256.0)\nMO_UNSIGNED_NARROW(u8, uint8_t, UINT8_MAX)\n",
    "MO_UNSIGNED_COMMON(u16, uint16_t, 65536.0)\nMO_UNSIGNED_NARROW(u16, uint16_t, UINT16_MAX)\n",
    "MO_UNSIGNED_COMMON(u32, uint32_t, 4294967296.0)\nMO_UNSIGNED_NARROW(u32, uint32_t, "
    "UINT32_MAX)\n",
    "MO_UNSIGNED_COMMON(u64, uint64_t, 18446744073709551616.0)\n",
    "MO_SIGNED_COMMON(i8, int8_t, uint8_t, INT8_MIN, INT8_MAX, 128.0)\n"
    "MO_SIGNED_NARROW(i8, int8_t, INT8_MIN, INT8_MAX)\n",
    "MO_SIGNED_COMMON(i16, int16_t, uint16_t, INT16_MIN, INT16_MAX, 32768.0)\n"
    "MO_SIGNED_NARROW(i16, int16_t, INT16_MIN, INT16_MAX)\n",
    "MO_SIGNED_COMMON(i32, int32_t, uint32_t, INT32_MIN, INT32_MAX, 2147483648.0)\n"
    "MO_SIGNED_NARROW(i32, int32_t, INT32_MIN, INT32_MAX)\n",
    "MO_SIGNED_COMMON(i64, int64_t, uint64_t, INT64_MIN, INT64_MAX, 9223372036854775808.0)\n",
};

struct NumericType {
    std::string_view suffix;
    std::string_view ctype;
};

constexpr std::array<NumericType, 8> numeric_types = {{
    {.suffix = "u8", .ctype = "uint8_t"},
    {.suffix = "u16", .ctype = "uint16_t"},
    {.suffix = "u32", .ctype = "uint32_t"},
    {.suffix = "u64", .ctype = "uint64_t"},
    {.suffix = "i8", .ctype = "int8_t"},
    {.suffix = "i16", .ctype = "int16_t"},
    {.suffix = "i32", .ctype = "int32_t"},
    {.suffix = "i64", .ctype = "int64_t"},
}};

constexpr std::uint32_t u64_bit = 3;
constexpr std::uint32_t i64_bit = 7;

}

void runtime_numeric_decls(Buffer& out, std::uint32_t mask) {
    if (mask == 0) {
        return;
    }

    out << "MO_RT double mo_trunc(double value);\n";
    out << "MO_RT int64_t mo_amount(uint64_t value);\n";

    for (std::uint32_t bit = 0; bit < numeric_types.size(); ++bit) {
        if ((mask & (1U << bit)) == 0) {
            continue;
        }

        const NumericType& type = numeric_types[bit];
        const std::string_view t = type.ctype;

        out << "MO_RT int mo_add_" << type.suffix << '(' << t << " a, " << t << " b, " << t
            << "* r);\n";
        out << "MO_RT int mo_sub_" << type.suffix << '(' << t << " a, " << t << " b, " << t
            << "* r);\n";
        out << "MO_RT int mo_mul_" << type.suffix << '(' << t << " a, " << t << " b, " << t
            << "* r);\n";
        out << "MO_RT " << t << " mo_wrap_" << type.suffix << "(uint64_t u);\n";
        out << "MO_RT int mo_div_" << type.suffix << '(' << t << " a, " << t << " b, " << t
            << "* r);\n";
        out << "MO_RT int mo_rem_" << type.suffix << '(' << t << " a, " << t << " b, " << t
            << "* r);\n";
        out << "MO_RT int mo_neg_" << type.suffix << '(' << t << " a, " << t << "* r);\n";
        out << "MO_RT int mo_shl_" << type.suffix << '(' << t << " a, int64_t n, " << t
            << "* r);\n";
        out << "MO_RT int mo_shr_" << type.suffix << '(' << t << " a, int64_t n, " << t
            << "* r);\n";
        out << "MO_RT int mo_f2i_" << type.suffix << "(double v, " << t << "* r);\n";
    }
    out << '\n';
}

void runtime_numeric(Buffer& out, std::uint32_t mask) {
    if (mask == 0) {
        return;
    }

    out << macros;
    for (std::uint32_t bit = 0; bit < groups.size(); ++bit) {
        if ((mask & (1U << bit)) == 0) {
            continue;
        }

        out << groups[bit];
        if (bit == u64_bit) {
            out << unsigned_wide;
        } else if (bit == i64_bit) {
            out << signed_wide;
        }
    }
    out << '\n';
}

}
