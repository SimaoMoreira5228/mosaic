#pragma once

#include <variant>

#include "ast/ids.hpp"
#include "interner.hpp"
#include "span.hpp"

namespace mosaic::front {

struct PathType {
    List<base::Symbol> segments;
    List<TypeId> generics;
};

struct RefType {
    TypeId inner;
    bool is_mut = false;
};

struct RawType {
    TypeId inner;
};

struct ArrayType {
    TypeId element;
    ExprId length;
};

struct FnPtrType {
    List<TypeId> params;
    TypeId ret;
    bool is_bound = false;
    bool is_once = false;
};

struct ConstType {
    ExprId value;
};

struct ErrorType {};

using TypeData =
    std::variant<PathType, RefType, RawType, ArrayType, FnPtrType, ErrorType, ConstType>;

struct Type {
    base::Span span;
    TypeData data;
};

}
