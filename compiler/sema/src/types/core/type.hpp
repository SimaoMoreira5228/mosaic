#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "ast/ids.hpp"

namespace mosaic::sema {

using TypeRef = front::Id<struct TypeRefTag>;

enum class TypeKind : std::uint8_t {
    Error,
    Never,
    Void,
    Bool,
    Char,
    Byte,
    I8,
    I16,
    I32,
    I64,
    Isize,
    U8,
    U16,
    U32,
    U64,
    Usize,
    F32,
    F64,
    CChar,
    CShort,
    CInt,
    CLong,
    CLongLong,
    CUChar,
    CUShort,
    CUInt,
    CULong,
    CULongLong,
    CFloat,
    CDouble,
    CSize,
    String,
    StringView,
    CStringView,
    ByteView,
    Ref,
    RefMut,
    Raw,
    Slice,
    SliceMut,
    Array,
    Adt,
    Fn,
    FnOnce,
    Closure,
    Distinct,
    Param,
    SelfParam,
    Infer,
    Const,
    ConstParam,
};

inline constexpr std::uint32_t primitive_count = static_cast<std::uint32_t>(TypeKind::ByteView) + 1;

struct TypeNode {
    TypeKind kind = TypeKind::Error;
    std::uint32_t a = 0;
    std::uint32_t b = 0;
    std::uint32_t c = 0;
};

[[nodiscard]] constexpr bool is_float(TypeKind kind) {
    return kind == TypeKind::F32 || kind == TypeKind::F64 || kind == TypeKind::CFloat ||
        kind == TypeKind::CDouble;
}

[[nodiscard]] constexpr bool is_integer(TypeKind kind) {
    const bool fixed = kind >= TypeKind::Byte && kind <= TypeKind::Usize;
    const bool foreign = kind >= TypeKind::CChar && kind <= TypeKind::CULongLong;
    return fixed || foreign || kind == TypeKind::CSize;
}

[[nodiscard]] constexpr bool is_signed(TypeKind kind) {
    switch (kind) {
    case TypeKind::I8:
    case TypeKind::I16:
    case TypeKind::I32:
    case TypeKind::I64:
    case TypeKind::Isize:
    case TypeKind::CShort:
    case TypeKind::CInt:
    case TypeKind::CLong:
    case TypeKind::CLongLong:
        return true;
    case TypeKind::CChar:
        return std::is_signed_v<char>;
    default:
        return false;
    }
}

[[nodiscard]] constexpr bool is_numeric(TypeKind kind) {
    return is_integer(kind) || is_float(kind);
}

[[nodiscard]] constexpr bool is_primitive(TypeKind kind) {
    return static_cast<std::uint32_t>(kind) < primitive_count;
}

[[nodiscard]] constexpr unsigned integer_bits(TypeKind kind) {
    switch (kind) {
    case TypeKind::I8:
    case TypeKind::U8:
    case TypeKind::Byte:
    case TypeKind::CChar:
    case TypeKind::CUChar:
        return 8;
    case TypeKind::I16:
    case TypeKind::U16:
    case TypeKind::CShort:
    case TypeKind::CUShort:
        return 16;
    case TypeKind::I32:
    case TypeKind::U32:
    case TypeKind::CInt:
    case TypeKind::CUInt:
        return 32;
    case TypeKind::CLong:
    case TypeKind::CULong:
        return sizeof(long) * 8;
    case TypeKind::Isize:
    case TypeKind::Usize:
    case TypeKind::CSize:
        return sizeof(std::size_t) * 8;
    default:
        return 64;
    }
}

[[nodiscard]] constexpr bool has_args(TypeKind kind) {
    return kind == TypeKind::Adt || kind == TypeKind::Fn || kind == TypeKind::FnOnce ||
        kind == TypeKind::Array;
}

[[nodiscard]] constexpr bool is_fn_signature(TypeKind kind) {
    return kind == TypeKind::Fn || kind == TypeKind::FnOnce;
}

[[nodiscard]] constexpr bool is_reference(TypeKind kind) {
    return kind == TypeKind::Ref || kind == TypeKind::RefMut;
}

[[nodiscard]] constexpr bool is_slice(TypeKind kind) {
    return kind == TypeKind::Slice || kind == TypeKind::SliceMut;
}

}
