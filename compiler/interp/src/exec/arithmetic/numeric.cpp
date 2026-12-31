#include "exec/arithmetic/numeric.hpp"

#include <cmath>
#include <limits>

namespace mosaic::interp {

namespace {

constexpr std::uint64_t max_scalar = 0x10FFFF;
constexpr std::uint64_t surrogate_first = 0xD800;
constexpr std::uint64_t surrogate_last = 0xDFFF;

std::uint64_t mask_of(unsigned bits) {
    return bits >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1;
}

std::int64_t signed_min(unsigned bits) {
    return bits >= 64 ? std::numeric_limits<std::int64_t>::min() : -(std::int64_t{1} << (bits - 1));
}

std::int64_t signed_max(unsigned bits) {
    return bits >= 64 ? std::numeric_limits<std::int64_t>::max()
                      : (std::int64_t{1} << (bits - 1)) - 1;
}

bool add_u64(uint64_t a, uint64_t b, uint64_t& out) {
    out = a + b;
    return out < a;
}

bool sub_u64(uint64_t a, uint64_t b, uint64_t& out) {
    const bool overflow = a < b;
    out = a - b;
    return overflow;
}

bool mul_u64(uint64_t a, uint64_t b, uint64_t& out) {
    if (a != 0 && b > UINT64_MAX / a) {
        return true;
    }
    out = a * b;
    return false;
}

bool add_i64(int64_t a, int64_t b, int64_t& out) {
    const uint64_t sum = static_cast<uint64_t>(a) + static_cast<uint64_t>(b);
    out = static_cast<int64_t>(sum);
    return ((a >= 0) == (b >= 0)) && ((out >= 0) != (a >= 0));
}

bool sub_i64(int64_t a, int64_t b, int64_t& out) {
    const uint64_t difference = static_cast<uint64_t>(a) - static_cast<uint64_t>(b);
    out = static_cast<int64_t>(difference);
    return ((a >= 0) != (b >= 0)) && ((out >= 0) != (a >= 0));
}

bool mul_i64(int64_t a, int64_t b, int64_t& out) {
    if (a == 0 || b == 0) {
        out = 0;
        return false;
    }
    const bool negative = (a < 0) != (b < 0);
    const uint64_t ua = a < 0 ? 0 - static_cast<uint64_t>(a) : static_cast<uint64_t>(a);
    const uint64_t ub = b < 0 ? 0 - static_cast<uint64_t>(b) : static_cast<uint64_t>(b);
    const uint64_t limit = negative ? static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 1
                                    : static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
    if (ua > limit / ub) {
        return true;
    }
    const uint64_t product = ua * ub;
    out = negative ? static_cast<int64_t>(0 - product) : static_cast<int64_t>(product);
    return false;
}

Arith checked_signed(
    mir::BinaryOp op,
    unsigned bits,
    std::int64_t lhs,
    std::int64_t rhs,
    std::uint64_t& out
) {
    std::int64_t result = 0;
    bool overflow = false;

    switch (op) {
    case mir::BinaryOp::Add:
        overflow = add_i64(lhs, rhs, result);
        break;
    case mir::BinaryOp::Sub:
        overflow = sub_i64(lhs, rhs, result);
        break;
    case mir::BinaryOp::Mul:
        overflow = mul_i64(lhs, rhs, result);
        break;
    case mir::BinaryOp::Div:
    case mir::BinaryOp::Rem:
        if (rhs == 0) {
            return Arith::DivideByZero;
        }
        if (rhs == -1) {
            overflow = lhs == signed_min(bits);
            result = op == mir::BinaryOp::Div && !overflow ? 0 - lhs : 0;
            break;
        }
        result = op == mir::BinaryOp::Div ? lhs / rhs : lhs % rhs;
        break;
    case mir::BinaryOp::Shl:
        if (rhs < 0 || rhs >= static_cast<std::int64_t>(bits)) {
            return Arith::Overflow;
        }
        result = sign_extend(static_cast<std::uint64_t>(lhs) << rhs, bits);
        break;
    case mir::BinaryOp::Shr:
        if (rhs < 0 || rhs >= static_cast<std::int64_t>(bits)) {
            return Arith::Overflow;
        }
        result = lhs >> rhs;
        break;
    default:
        return Arith::Overflow;
    }

    if (overflow || result < signed_min(bits) || result > signed_max(bits)) {
        return Arith::Overflow;
    }

    out = truncate(static_cast<std::uint64_t>(result), bits);
    return Arith::Ok;
}

Arith checked_unsigned(
    mir::BinaryOp op,
    unsigned bits,
    std::uint64_t lhs,
    std::uint64_t rhs,
    std::uint64_t& out
) {
    std::uint64_t result = 0;
    bool overflow = false;

    switch (op) {
    case mir::BinaryOp::Add:
        overflow = add_u64(lhs, rhs, result);
        break;
    case mir::BinaryOp::Sub:
        overflow = sub_u64(lhs, rhs, result);
        break;
    case mir::BinaryOp::Mul:
        overflow = mul_u64(lhs, rhs, result);
        break;
    case mir::BinaryOp::Div:
    case mir::BinaryOp::Rem:
        if (rhs == 0) {
            return Arith::DivideByZero;
        }
        result = op == mir::BinaryOp::Div ? lhs / rhs : lhs % rhs;
        break;
    case mir::BinaryOp::Shl:
        if (rhs >= bits) {
            return Arith::Overflow;
        }
        result = (lhs << rhs) & mask_of(bits);
        break;
    case mir::BinaryOp::Shr:
        if (rhs >= bits) {
            return Arith::Overflow;
        }
        result = lhs >> rhs;
        break;
    default:
        return Arith::Overflow;
    }

    if (overflow || result > mask_of(bits)) {
        return Arith::Overflow;
    }

    out = result;
    return Arith::Ok;
}

}

IntSpec int_spec(sema::TypeKind kind) {
    return IntSpec{.bits = sema::integer_bits(kind), .is_signed = sema::is_signed(kind)};
}

std::int64_t sign_extend(std::uint64_t raw, unsigned bits) {
    if (bits >= 64) {
        return static_cast<std::int64_t>(raw);
    }

    const std::uint64_t sign = std::uint64_t{1} << (bits - 1);
    const std::uint64_t value = raw & mask_of(bits);
    return static_cast<std::int64_t>((value ^ sign) - sign);
}

std::uint64_t truncate(std::uint64_t raw, unsigned bits) {
    return raw & mask_of(bits);
}

Arith checked_int(
    mir::BinaryOp op,
    IntSpec spec,
    std::uint64_t lhs,
    std::uint64_t rhs,
    std::uint64_t& out
) {
    if (spec.is_signed) {
        return checked_signed(
            op,
            spec.bits,
            sign_extend(lhs, spec.bits),
            sign_extend(rhs, spec.bits),
            out
        );
    }
    return checked_unsigned(op, spec.bits, truncate(lhs, spec.bits), truncate(rhs, spec.bits), out);
}

Arith wrapping_int(
    mir::BinaryOp op,
    IntSpec spec,
    std::uint64_t lhs,
    std::uint64_t rhs,
    std::uint64_t& out
) {
    switch (op) {
    case mir::BinaryOp::Add:
        out = truncate(lhs + rhs, spec.bits);
        return Arith::Ok;
    case mir::BinaryOp::Sub:
        out = truncate(lhs - rhs, spec.bits);
        return Arith::Ok;
    case mir::BinaryOp::Mul:
        out = truncate(lhs * rhs, spec.bits);
        return Arith::Ok;
    case mir::BinaryOp::BitAnd:
        out = lhs & rhs;
        return Arith::Ok;
    case mir::BinaryOp::BitOr:
        out = lhs | rhs;
        return Arith::Ok;
    case mir::BinaryOp::BitXor:
        out = lhs ^ rhs;
        return Arith::Ok;
    default:
        return checked_int(op, spec, lhs, rhs, out);
    }
}

bool compare_int(mir::BinaryOp op, IntSpec spec, std::uint64_t lhs, std::uint64_t rhs) {
    if (spec.is_signed) {
        const std::int64_t a = sign_extend(lhs, spec.bits);
        const std::int64_t b = sign_extend(rhs, spec.bits);

        switch (op) {
        case mir::BinaryOp::Eq:
            return a == b;
        case mir::BinaryOp::Ne:
            return a != b;
        case mir::BinaryOp::Lt:
            return a < b;
        case mir::BinaryOp::Le:
            return a <= b;
        case mir::BinaryOp::Gt:
            return a > b;
        default:
            return a >= b;
        }
    }

    const std::uint64_t a = truncate(lhs, spec.bits);
    const std::uint64_t b = truncate(rhs, spec.bits);

    switch (op) {
    case mir::BinaryOp::Eq:
        return a == b;
    case mir::BinaryOp::Ne:
        return a != b;
    case mir::BinaryOp::Lt:
        return a < b;
    case mir::BinaryOp::Le:
        return a <= b;
    case mir::BinaryOp::Gt:
        return a > b;
    default:
        return a >= b;
    }
}

bool negate_int(IntSpec spec, std::uint64_t value, std::uint64_t& out) {
    if (!spec.is_signed) {
        out = truncate(0 - value, spec.bits);
        return value == 0;
    }

    const std::int64_t signed_value = sign_extend(value, spec.bits);
    if (signed_value == signed_min(spec.bits)) {
        return false;
    }

    out = truncate(static_cast<std::uint64_t>(0 - signed_value), spec.bits);
    return true;
}

double float_arith(mir::BinaryOp op, double lhs, double rhs) {
    switch (op) {
    case mir::BinaryOp::Add:
        return lhs + rhs;
    case mir::BinaryOp::Sub:
        return lhs - rhs;
    case mir::BinaryOp::Mul:
        return lhs * rhs;
    case mir::BinaryOp::Div:
        return lhs / rhs;
    default:
        return std::fmod(lhs, rhs);
    }
}

float float_arith(mir::BinaryOp op, float lhs, float rhs) {
    switch (op) {
    case mir::BinaryOp::Add:
        return lhs + rhs;
    case mir::BinaryOp::Sub:
        return lhs - rhs;
    case mir::BinaryOp::Mul:
        return lhs * rhs;
    case mir::BinaryOp::Div:
        return lhs / rhs;
    default:
        return std::fmod(lhs, rhs);
    }
}

bool compare_float(mir::BinaryOp op, double lhs, double rhs) {
    switch (op) {
    case mir::BinaryOp::Eq:
        return lhs == rhs;
    case mir::BinaryOp::Ne:
        return lhs != rhs;
    case mir::BinaryOp::Lt:
        return lhs < rhs;
    case mir::BinaryOp::Le:
        return lhs <= rhs;
    case mir::BinaryOp::Gt:
        return lhs > rhs;
    default:
        return lhs >= rhs;
    }
}

bool float_to_int(double value, IntSpec spec, std::uint64_t& out) {
    if (std::isnan(value)) {
        return false;
    }

    const double truncated = std::trunc(value);
    const double limit = std::ldexp(1.0, static_cast<int>(spec.bits) - (spec.is_signed ? 1 : 0));
    const double lowest = spec.is_signed ? -limit : 0.0;

    if (!(truncated >= lowest && truncated < limit)) {
        return false;
    }

    if (spec.is_signed) {
        out = truncate(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)), spec.bits);
    } else {
        out = static_cast<std::uint64_t>(truncated);
    }
    return true;
}

bool valid_scalar(std::uint64_t value) {
    return value <= max_scalar && !(value >= surrogate_first && value <= surrogate_last);
}

}
