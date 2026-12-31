#pragma once

#include <cstdint>
#include <variant>

#include "ast/ids.hpp"
#include "interner.hpp"
#include "span.hpp"

namespace mosaic::front {

struct Attr {
    base::Span span;
    base::Symbol name;
    List<base::Symbol> path;
    List<ExprId> args;
    bool has_args = false;
};

enum class Receiver : std::uint8_t {
    None,
    Value,
    Ref,
    RefMut,
};

struct Param {
    base::Span span;
    base::Symbol name;
    TypeId type;
    ExprId default_value;
    base::Span name_span{};
};

struct GenericParam {
    base::Span span;
    base::Symbol name;
    List<TypeId> bounds;
    base::Span name_span{};
    bool is_const = false;
    TypeId type;
};

struct FnItem {
    base::Symbol name;
    List<GenericParam> generics;
    Receiver receiver = Receiver::None;
    List<Param> params;
    TypeId ret;
    ExprId body;
    bool is_static = false;
    bool is_unsafe = false;
    bool is_const = false;
    bool is_extern_c = false;
    bool is_generator = false;
    base::Span name_span{};
};

struct Field {
    base::Span span;
    base::Symbol name;
    TypeId type;
    bool is_pub = false;
    base::Span name_span{};
    List<Attr> attrs;
};

struct StructItem {
    base::Symbol name;
    List<GenericParam> generics;
    List<TypeId> conforms;
    List<Field> fields;
    List<ItemId> methods;
    bool is_attribute = false;
    base::Span name_span{};
};

enum class VariantKind : std::uint8_t {
    Unit,
    Tuple,
    Struct,
};

struct Variant {
    base::Span span;
    base::Symbol name;
    VariantKind kind = VariantKind::Unit;
    List<TypeId> elements;
    List<Field> fields;
    base::Span name_span{};
    List<Attr> attrs;
};

struct EnumItem {
    base::Symbol name;
    List<GenericParam> generics;
    List<TypeId> conforms;
    List<Variant> variants;
    base::Span name_span{};
};

struct InterfaceItem {
    base::Symbol name;
    List<GenericParam> generics;
    List<TypeId> bounds;
    List<ItemId> methods;
    base::Span name_span{};
};

struct ExtendItem {
    List<GenericParam> generics;
    TypeId target;
    List<TypeId> conforms;
    List<ItemId> methods;
};

struct ConstItem {
    base::Symbol name;
    TypeId type;
    ExprId value;
    base::Span name_span{};
};

struct TypeAliasItem {
    base::Symbol name;
    TypeId aliased;
    bool is_distinct = false;
    base::Span name_span{};
};

struct TestItem {
    base::Symbol name;
    ExprId body;
    base::Span name_span{};
};

struct ErrorItem {};

using ItemData = std::variant<
    FnItem,
    StructItem,
    EnumItem,
    InterfaceItem,
    ExtendItem,
    ConstItem,
    TypeAliasItem,
    TestItem,
    ErrorItem>;

struct Item {
    base::Span span;
    List<Attr> attrs;
    bool is_pub = false;
    ItemData data;
};

}
