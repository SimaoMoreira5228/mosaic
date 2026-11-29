#pragma once

#include <cstdint>

#include "ast/ids.hpp"
#include "ids.hpp"
#include "ir/mir_ids.hpp"
#include "ir/place.hpp"
#include "types/core/type.hpp"

namespace mosaic::mir {

struct TypeArg {
    sema::TypeRef param;
    sema::TypeRef type;
};

enum class ConstKind : std::uint8_t {
    Unit,
    Bool,
    Int,
    Float,
    Char,
    Str,
    Null,
    Item,
};

struct Constant {
    ConstKind kind = ConstKind::Unit;
    sema::TypeRef type = {};
    std::uint64_t bits = 0;
    front::ByteRange text = {};
    sema::DefId def = {};
    List<TypeArg> type_args = {};
};

enum class OperandKind : std::uint8_t {
    Copy,
    Move,
    Destructure,
    Constant,
};

[[nodiscard]] constexpr bool is_move_operand(OperandKind kind) {
    return kind == OperandKind::Move || kind == OperandKind::Destructure;
}

struct Operand {
    OperandKind kind = OperandKind::Constant;
    Place place = {};
    ConstId constant = {};
};

}
