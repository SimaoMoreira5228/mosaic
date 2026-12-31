#include "types/print/print.hpp"

#include <array>
#include <string_view>

#include "types/adt/adt.hpp"
#include "types/core/typed.hpp"

namespace mosaic::sema {

namespace {

constexpr std::array<std::string_view, primitive_count> primitive_names = {
    "{error}", "!",          "void",    "bool",     "char",        "byte",          "i8",
    "i16",     "i32",        "i64",     "isize",    "u8",          "u16",           "u32",
    "u64",     "usize",      "f32",     "f64",      "c_char",      "c_short",       "c_int",
    "c_long",  "c_longlong", "c_uchar", "c_ushort", "c_uint",      "c_ulong",       "c_ulonglong",
    "c_float", "c_double",   "c_size",  "string",   "string_view", "c_string_view", "byte_view",
};

}

std::string TypePrinter::show(TypeRef type) {
    std::string out;
    write(out, type, 0);
    return out;
}

void TypePrinter::write_list(std::string& out, std::span<const TypeRef> list, std::size_t depth) {
    bool first = true;

    for (const TypeRef item : list) {
        if (!first) {
            out += ", ";
        }
        write(out, item, depth + 1);
        first = false;
    }
}

void TypePrinter::write_param(std::string& out, const TypeNode& node) {
    if (node.b == builtin_unit) {
        out += node.a == 0 ? "T" : "E";
        return;
    }

    const auto& params = package_.ast(node.b).generic_params;
    const front::List<front::GenericParam> one{.start = node.a, .count = 1};
    out += interner_.resolve(params[one][0].name);
}

void TypePrinter::write(std::string& out, TypeRef type, std::size_t depth) {
    if (!type.valid()) {
        out += "{unknown}";
        return;
    }
    if (depth >= max_type_depth) {
        out += "...";
        return;
    }

    if (inference_ != nullptr) {
        type = inference_->resolve(type);
    }

    const TypeNode node = types_.node(type);

    if (is_primitive(node.kind)) {
        out += primitive_names[static_cast<std::size_t>(node.kind)];
        return;
    }

    switch (node.kind) {
    case TypeKind::Ref:
    case TypeKind::RefMut:
        out += node.kind == TypeKind::RefMut ? "&mut " : "&";
        write(out, TypeRef{node.a}, depth + 1);
        break;
    case TypeKind::Raw:
    case TypeKind::Slice:
    case TypeKind::SliceMut:
        out += node.kind == TypeKind::Raw  ? "raw<"
            : node.kind == TypeKind::Slice ? "slice<"
                                           : "slice_mut<";
        write(out, TypeRef{node.a}, depth + 1);
        out += '>';
        break;
    case TypeKind::Array: {
        write(out, TypeRef{node.a}, depth + 1);
        const TypeRef length = types_.array_length_type(type);
        out += '[';
        write(out, length, depth + 1);
        out += ']';
        break;
    }
    case TypeKind::Adt: {
        const std::string_view name = interner_.resolve(package_.defs[DefId{node.a}].name);
        if (name.starts_with('(')) {
            out += '(';
            write_list(out, types_.args_of(node), depth);
            out += ')';
            break;
        }

        out += name;
        if (node.c == 0) {
            break;
        }
        out += '<';
        write_list(out, types_.args_of(node), depth);
        out += '>';
        break;
    }
    case TypeKind::Fn:
    case TypeKind::FnOnce:
        out += node.kind == TypeKind::FnOnce ? "fn_once(" : "fn(";
        write_list(out, types_.args_of(node), depth);
        out += ") -> ";
        write(out, TypeRef{node.a}, depth + 1);
        break;
    case TypeKind::Distinct:
        out += interner_.resolve(package_.defs[DefId{node.a}].name);
        break;
    case TypeKind::Closure:
        out += "closure#" + std::to_string(node.a);
        break;
    case TypeKind::Param:
    case TypeKind::ConstParam:
        write_param(out, node);
        break;
    case TypeKind::Const:
        out += std::to_string(types_.const_bits(type));
        break;
    case TypeKind::SelfParam:
        out += "Self";
        break;
    case TypeKind::Infer: {
        const VarKind kind = inference_ != nullptr ? inference_->kind_of(node.a) : VarKind::General;
        out += kind == VarKind::Int  ? "{integer}"
            : kind == VarKind::Float ? "{float}"
            : kind == VarKind::Const ? "{const}"
                                     : "_";
        break;
    }
    default:
        break;
    }
}

std::string type_name(
    const Typed& typed,
    const Package& package,
    const base::Interner& interner,
    TypeRef type
) {
    return TypePrinter(typed.types, package, interner, nullptr).show(type);
}

std::string type_name(
    const TypeTable& types,
    const Package& package,
    const base::Interner& interner,
    TypeRef type
) {
    return TypePrinter(types, package, interner, nullptr).show(type);
}

}
