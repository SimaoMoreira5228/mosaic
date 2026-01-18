#pragma once

#include <string_view>

#include "ir/rvalue.hpp"
#include "ir/stmt.hpp"
#include "ir/terminator.hpp"

namespace mosaic::mir {

[[nodiscard]] constexpr std::string_view name_of(BinaryOp op) {
    switch (op) {
    case BinaryOp::Add:
        return "Add";
    case BinaryOp::Sub:
        return "Sub";
    case BinaryOp::Mul:
        return "Mul";
    case BinaryOp::Div:
        return "Div";
    case BinaryOp::Rem:
        return "Rem";
    case BinaryOp::BitAnd:
        return "BitAnd";
    case BinaryOp::BitOr:
        return "BitOr";
    case BinaryOp::BitXor:
        return "BitXor";
    case BinaryOp::Shl:
        return "Shl";
    case BinaryOp::Shr:
        return "Shr";
    case BinaryOp::Eq:
        return "Eq";
    case BinaryOp::Ne:
        return "Ne";
    case BinaryOp::Lt:
        return "Lt";
    case BinaryOp::Le:
        return "Le";
    case BinaryOp::Gt:
        return "Gt";
    case BinaryOp::Ge:
        return "Ge";
    }
    return "?";
}

[[nodiscard]] constexpr std::string_view name_of(UnaryOp op) {
    switch (op) {
    case UnaryOp::Not:
        return "Not";
    case UnaryOp::BitNot:
        return "BitNot";
    case UnaryOp::Negate:
        return "Neg";
    case UnaryOp::Sqrt:
        return "Sqrt";
    }
    return "?";
}

[[nodiscard]] constexpr std::string_view name_of(CastKind kind) {
    switch (kind) {
    case CastKind::IntToInt:
        return "int_to_int";
    case CastKind::IntToFloat:
        return "int_to_float";
    case CastKind::FloatToInt:
        return "float_to_int";
    case CastKind::FloatToFloat:
        return "float_to_float";
    case CastKind::BoolToInt:
        return "bool_to_int";
    case CastKind::CharToInt:
        return "char_to_int";
    case CastKind::IntToChar:
        return "int_to_char";
    case CastKind::EnumToInt:
        return "enum_to_int";
    case CastKind::PtrToPtr:
        return "ptr_to_ptr";
    case CastKind::PtrToInt:
        return "ptr_to_int";
    case CastKind::IntToPtr:
        return "int_to_ptr";
    case CastKind::RefToPtr:
        return "ref_to_ptr";
    case CastKind::Coerce:
        return "coerce";
    }
    return "?";
}

[[nodiscard]] constexpr std::string_view name_of(TrapKind kind) {
    switch (kind) {
    case TrapKind::Overflow:
        return "overflow";
    case TrapKind::BoundsCheck:
        return "bounds_check";
    case TrapKind::SliceRange:
        return "slice_range";
    case TrapKind::AssertFailed:
        return "assert_failed";
    case TrapKind::CastRange:
        return "cast_range";
    case TrapKind::Unreachable:
        return "unreachable";
    }
    return "?";
}

[[nodiscard]] constexpr std::string_view name_of(ObligationKind kind) {
    switch (kind) {
    case ObligationKind::Defer:
        return "defer";
    case ObligationKind::ErrDefer:
        return "errdefer";
    case ObligationKind::Drop:
        return "drop";
    }
    return "?";
}

[[nodiscard]] constexpr std::string_view name_of(ObligationAction action) {
    switch (action) {
    case ObligationAction::Register:
        return "register";
    case ObligationAction::Run:
        return "run";
    case ObligationAction::Discharge:
        return "discharge";
    }
    return "?";
}

}
