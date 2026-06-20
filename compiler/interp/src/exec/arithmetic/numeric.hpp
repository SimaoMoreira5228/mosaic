#pragma once

#include <cstdint>

#include "ir/rvalue.hpp"
#include "types/core/type.hpp"

namespace mosaic::interp {

struct IntSpec {
    unsigned bits = 64;
    bool is_signed = false;
};

enum class Arith : std::uint8_t {
    Ok,
    Overflow,
    DivideByZero,
};

[[nodiscard]] IntSpec int_spec(sema::TypeKind kind);

[[nodiscard]] std::int64_t sign_extend(std::uint64_t raw, unsigned bits);

[[nodiscard]] std::uint64_t truncate(std::uint64_t raw, unsigned bits);

[[nodiscard]] Arith checked_int(
    mir::BinaryOp op,
    IntSpec spec,
    std::uint64_t lhs,
    std::uint64_t rhs,
    std::uint64_t& out
);

[[nodiscard]] Arith wrapping_int(
    mir::BinaryOp op,
    IntSpec spec,
    std::uint64_t lhs,
    std::uint64_t rhs,
    std::uint64_t& out
);

[[nodiscard]] bool
compare_int(mir::BinaryOp op, IntSpec spec, std::uint64_t lhs, std::uint64_t rhs);

[[nodiscard]] bool negate_int(IntSpec spec, std::uint64_t value, std::uint64_t& out);

[[nodiscard]] double float_arith(mir::BinaryOp op, double lhs, double rhs);

[[nodiscard]] float float_arith(mir::BinaryOp op, float lhs, float rhs);

[[nodiscard]] bool compare_float(mir::BinaryOp op, double lhs, double rhs);

[[nodiscard]] bool float_to_int(double value, IntSpec spec, std::uint64_t& out);

[[nodiscard]] bool valid_scalar(std::uint64_t value);

}
