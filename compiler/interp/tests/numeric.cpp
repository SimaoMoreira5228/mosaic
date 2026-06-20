#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "exec/arithmetic/numeric.hpp"
#include "memory/memory.hpp"

namespace mosaic::interp {

namespace {

constexpr IntSpec i8_spec{.bits = 8, .is_signed = true};
constexpr IntSpec u8_spec{.bits = 8, .is_signed = false};
constexpr IntSpec i64_spec{.bits = 64, .is_signed = true};
constexpr IntSpec u64_spec{.bits = 64, .is_signed = false};

std::uint64_t raw(std::int64_t value) {
    return static_cast<std::uint64_t>(value);
}

TEST(Numeric, SignExtensionAndTruncationRoundTrip) {
    EXPECT_EQ(sign_extend(0xFF, 8), -1);
    EXPECT_EQ(sign_extend(0x7F, 8), 127);
    EXPECT_EQ(sign_extend(0x8000, 16), -32768);
    EXPECT_EQ(truncate(raw(-1), 16), 0xFFFFU);
    EXPECT_EQ(sign_extend(raw(-5), 64), -5);
}

TEST(Numeric, CheckedAddDetectsBothDirections) {
    std::uint64_t out = 0;

    EXPECT_EQ(checked_int(mir::BinaryOp::Add, i8_spec, raw(100), raw(27), out), Arith::Ok);
    EXPECT_EQ(sign_extend(out, 8), 127);
    EXPECT_EQ(checked_int(mir::BinaryOp::Add, i8_spec, raw(100), raw(28), out), Arith::Overflow);
    EXPECT_EQ(checked_int(mir::BinaryOp::Add, i8_spec, raw(-100), raw(-29), out), Arith::Overflow);
    EXPECT_EQ(checked_int(mir::BinaryOp::Add, u8_spec, 200, 56, out), Arith::Overflow);
    EXPECT_EQ(checked_int(mir::BinaryOp::Add, u8_spec, 200, 55, out), Arith::Ok);
    EXPECT_EQ(out, 255U);
}

TEST(Numeric, CheckedSubtractOnUnsignedBorrows) {
    std::uint64_t out = 0;

    EXPECT_EQ(checked_int(mir::BinaryOp::Sub, u8_spec, 5, 5, out), Arith::Ok);
    EXPECT_EQ(checked_int(mir::BinaryOp::Sub, u8_spec, 5, 6, out), Arith::Overflow);
    EXPECT_EQ(
        checked_int(
            mir::BinaryOp::Sub,
            i64_spec,
            raw(std::numeric_limits<std::int64_t>::min()),
            1,
            out
        ),
        Arith::Overflow
    );
}

TEST(Numeric, CheckedMultiplyUsesFullWidthProducts) {
    std::uint64_t out = 0;

    EXPECT_EQ(checked_int(mir::BinaryOp::Mul, i8_spec, raw(16), raw(8), out), Arith::Overflow);
    EXPECT_EQ(checked_int(mir::BinaryOp::Mul, i8_spec, raw(-16), raw(8), out), Arith::Ok);
    EXPECT_EQ(sign_extend(out, 8), -128);
    EXPECT_EQ(
        checked_int(mir::BinaryOp::Mul, u64_spec, ~std::uint64_t{0}, 2, out),
        Arith::Overflow
    );
}

TEST(Numeric, DivisionEdges) {
    std::uint64_t out = 0;

    EXPECT_EQ(checked_int(mir::BinaryOp::Div, i8_spec, raw(7), 0, out), Arith::DivideByZero);
    EXPECT_EQ(checked_int(mir::BinaryOp::Rem, u8_spec, 7, 0, out), Arith::DivideByZero);
    EXPECT_EQ(checked_int(mir::BinaryOp::Div, i8_spec, raw(-128), raw(-1), out), Arith::Overflow);
    EXPECT_EQ(checked_int(mir::BinaryOp::Rem, i8_spec, raw(-128), raw(-1), out), Arith::Overflow);
    EXPECT_EQ(
        checked_int(
            mir::BinaryOp::Div,
            i64_spec,
            raw(std::numeric_limits<std::int64_t>::min()),
            raw(-1),
            out
        ),
        Arith::Overflow
    );
    EXPECT_EQ(checked_int(mir::BinaryOp::Div, i8_spec, raw(-7), raw(2), out), Arith::Ok);
    EXPECT_EQ(sign_extend(out, 8), -3);
    EXPECT_EQ(checked_int(mir::BinaryOp::Rem, i8_spec, raw(-7), raw(2), out), Arith::Ok);
    EXPECT_EQ(sign_extend(out, 8), -1);
}

TEST(Numeric, ShiftsRejectAmountsAtOrAboveTheWidth) {
    std::uint64_t out = 0;

    EXPECT_EQ(checked_int(mir::BinaryOp::Shl, u8_spec, 1, 7, out), Arith::Ok);
    EXPECT_EQ(out, 128U);
    EXPECT_EQ(checked_int(mir::BinaryOp::Shl, u8_spec, 1, 8, out), Arith::Overflow);
    EXPECT_EQ(checked_int(mir::BinaryOp::Shl, u8_spec, 0xFF, 4, out), Arith::Ok);
    EXPECT_EQ(out, 0xF0U);
    EXPECT_EQ(checked_int(mir::BinaryOp::Shr, i8_spec, raw(-128), 7, out), Arith::Ok);
    EXPECT_EQ(sign_extend(out, 8), -1);
    EXPECT_EQ(checked_int(mir::BinaryOp::Shr, i8_spec, raw(1), raw(-1), out), Arith::Overflow);
}

TEST(Numeric, WrappingArithmeticTruncatesToTheWidth) {
    std::uint64_t out = 0;

    EXPECT_EQ(wrapping_int(mir::BinaryOp::Add, u8_spec, 255, 2, out), Arith::Ok);
    EXPECT_EQ(out, 1U);
    EXPECT_EQ(wrapping_int(mir::BinaryOp::Sub, u8_spec, 0, 1, out), Arith::Ok);
    EXPECT_EQ(out, 255U);
    EXPECT_EQ(wrapping_int(mir::BinaryOp::BitXor, u8_spec, 0xF0, 0xFF, out), Arith::Ok);
    EXPECT_EQ(out, 0x0FU);
}

TEST(Numeric, ComparisonsRespectSignedness) {
    EXPECT_TRUE(compare_int(mir::BinaryOp::Lt, i8_spec, raw(-1), 1));
    EXPECT_FALSE(compare_int(mir::BinaryOp::Lt, u8_spec, 0xFF, 1));
    EXPECT_TRUE(compare_int(mir::BinaryOp::Ge, i64_spec, raw(-5), raw(-5)));
    EXPECT_TRUE(compare_int(mir::BinaryOp::Ne, u64_spec, 1, 2));
}

TEST(Numeric, NegationFailsOnlyAtTheMinimum) {
    std::uint64_t out = 0;

    EXPECT_TRUE(negate_int(i8_spec, raw(127), out));
    EXPECT_EQ(sign_extend(out, 8), -127);
    EXPECT_FALSE(negate_int(i8_spec, raw(-128), out));
    EXPECT_TRUE(negate_int(i64_spec, raw(-5), out));
    EXPECT_EQ(out, 5U);
}

TEST(Numeric, FloatToIntegerRejectsNanAndOverflow) {
    std::uint64_t out = 0;

    EXPECT_TRUE(float_to_int(-2.9, i8_spec, out));
    EXPECT_EQ(sign_extend(out, 8), -2);
    EXPECT_TRUE(float_to_int(-0.5, u8_spec, out));
    EXPECT_EQ(out, 0U);
    EXPECT_FALSE(float_to_int(256.0, u8_spec, out));
    EXPECT_FALSE(float_to_int(128.0, i8_spec, out));
    EXPECT_TRUE(float_to_int(-128.0, i8_spec, out));
    EXPECT_FALSE(float_to_int(std::nan(""), i64_spec, out));
    EXPECT_FALSE(float_to_int(9223372036854775808.0, i64_spec, out));
    EXPECT_TRUE(float_to_int(18446744073709549568.0, u64_spec, out));
}

TEST(Numeric, ScalarValuesExcludeSurrogatesAndTheTop) {
    EXPECT_TRUE(valid_scalar(0x41));
    EXPECT_TRUE(valid_scalar(0x10FFFF));
    EXPECT_FALSE(valid_scalar(0x110000));
    EXPECT_FALSE(valid_scalar(0xD800));
    EXPECT_FALSE(valid_scalar(0xDFFF));
    EXPECT_TRUE(valid_scalar(0xE000));
}

TEST(Memory, AllocationsAreZeroedAndAligned) {
    Memory memory(1U << 20U);

    const std::uint64_t first = memory.allocate(24, 16);
    EXPECT_EQ(first % 16, 0U);
    memory.store<std::uint64_t>(first, 0xDEADBEEF);
    memory.release(first);

    const std::uint64_t again = memory.allocate(24, 16);
    EXPECT_EQ(again, first);
    EXPECT_EQ(memory.load<std::uint64_t>(again), 0U);
    EXPECT_FALSE(memory.faulted());
}

TEST(Memory, AccessOutsideAllocationsFaultsInsteadOfReading) {
    Memory memory(1U << 20U);
    const std::uint64_t address = memory.allocate(8, 8);

    EXPECT_EQ(memory.load<std::uint32_t>(0), 0U);
    EXPECT_TRUE(memory.faulted());

    Memory other(1U << 20U);
    other.store<std::uint64_t>(address + (1U << 24U), 1);
    EXPECT_TRUE(other.faulted());
}

TEST(Memory, StackLimitIsEnforced) {
    Memory memory(4096);

    EXPECT_NE(memory.allocate(1024, 16), 0U);
    EXPECT_EQ(memory.allocate(8192, 16), 0U);
    EXPECT_TRUE(memory.exhausted());
}

TEST(Memory, CopiesMayOverlap) {
    Memory memory(1U << 20U);
    const std::uint64_t address = memory.allocate(16, 8);

    for (std::uint8_t i = 0; i < 8; ++i) {
        memory.store<std::uint8_t>(address + i, i);
    }
    memory.copy(address + 2, address, 6);

    EXPECT_EQ(memory.load<std::uint8_t>(address + 2), 0U);
    EXPECT_EQ(memory.load<std::uint8_t>(address + 7), 5U);
}

}

}
