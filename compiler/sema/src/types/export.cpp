#include "types/export.hpp"

#include <algorithm>
#include <format>
#include <variant>

#include "types/errors.hpp"
#include "types/print.hpp"

namespace mosaic::sema {

namespace {

bool scalar_kind(TypeKind kind) {
    return is_integer(kind) || is_float(kind) || kind == TypeKind::Bool || kind == TypeKind::Char;
}

}

bool exportable_type(const Typed& typed, TypeRef type, bool behind_pointer, std::string& why) {
    if (!type.valid()) {
        why = "the type is unresolved";
        return false;
    }

    const TypeKind kind = typed.types.kind(type);

    switch (kind) {
    case TypeKind::Void:
    case TypeKind::Never:
        why = kind == TypeKind::Void ? "`void` is only valid as the return type"
                                     : "the never type has no C representation";
        return false;
    case TypeKind::String:
        why = "owning `string` values stay on the Mosaic side; pass `string_view` or "
              "`c_string_view`";
        return false;
    case TypeKind::StringView:
        return true;
    case TypeKind::CStringView:
        if (behind_pointer) {
            why = "a pointer to `c_string_view` cannot be lowered: the internal value is a "
                  "pointer and length pair, not a `const char*`";
            return false;
        }
        return true;
    case TypeKind::Ref:
    case TypeKind::RefMut:
        return exportable_type(typed, typed.types.inner(type), true, why);
    case TypeKind::Raw: {
        const TypeRef inner = typed.types.inner(type);
        if (typed.types.kind(inner) == TypeKind::Void) {
            return true;
        }
        return exportable_type(typed, inner, true, why);
    }
    case TypeKind::Slice:
    case TypeKind::SliceMut: {
        const TypeRef element = typed.types.element(type);
        if (!scalar_kind(typed.types.kind(element))) {
            why = "slice elements must be integers, floats, `bool` or `char`";
            return false;
        }
        return true;
    }
    case TypeKind::Adt: {
        const DefId def = typed.types.adt_def(type);
        if (def == typed.prelude.option) {
            const std::span<const TypeRef> args = typed.types.args(type);
            if (args.size() != 1 || !is_reference(typed.types.kind(args[0]))) {
                why = "only `Option<&T>` and `Option<&mut T>` lower to C (the null niche)";
                return false;
            }
            if (behind_pointer) {
                why = "a pointer to `Option<&T>` cannot be lowered: the internal value is a "
                      "tagged struct, not a pointer";
                return false;
            }
            return exportable_type(typed, args[0], true, why);
        }

        const AdtInfo* info = typed.adts.find(def);
        if (info == nullptr || !info->is_enum) {
            why = "structs have no exported ABI lowering";
            return false;
        }
        if (!typed.types.args(type).empty()) {
            why = "generic enums have no exported ABI lowering";
            return false;
        }
        for (const VariantInfo& variant : typed.adts.variants_of(*info)) {
            if (variant.count != 0) {
                why = "enums with payload variants have no exported ABI lowering; only "
                      "payload-free enums cross the boundary";
                return false;
            }
        }
        return true;
    }
    case TypeKind::Array:
        why = "arrays have no exported ABI lowering; use a slice";
        return false;
    case TypeKind::Fn:
    case TypeKind::Closure:
        why = "function pointers and closures cannot cross the exported boundary yet";
        return false;
    case TypeKind::Distinct:
        why = "distinct types have no exported ABI lowering";
        return false;
    case TypeKind::Param:
    case TypeKind::SelfParam:
        why = "exported functions cannot be generic";
        return false;
    case TypeKind::Error:
    case TypeKind::Infer:
        why = "the type is unresolved";
        return false;
    default:
        break;
    }

    if (scalar_kind(kind)) {
        return true;
    }

    why = "the type has no C representation";
    return false;
}

std::optional<std::string> export_symbol(
    const Package& package,
    base::Diagnostics& diagnostics,
    const front::Ast& ast,
    const front::Attr& attr,
    const Def& def
) {
    const base::FileId file = package.units[def.unit].file;

    const std::span<const front::ExprId> args = ast.expr_lists[attr.args];
    if (args.size() != 1) {
        diagnostics.error(
            type_error::export_abi,
            file,
            attr.span,
            "`@export` needs exactly one string literal naming the C symbol"
        );
        return std::nullopt;
    }

    const auto* literal = std::get_if<front::LiteralExpr>(&ast.exprs[args[0]].data);
    if (literal == nullptr || literal->literal.kind != front::LiteralKind::String) {
        diagnostics.error(
            type_error::export_abi,
            file,
            ast.exprs[args[0]].span,
            "the `@export` name must be a string literal"
        );
        return std::nullopt;
    }

    const std::string_view text = ast.strings[literal->literal.bytes()];
    const auto is_start = [](char byte) {
        return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || byte == '_';
    };
    const auto is_body = [&](char byte) {
        return is_start(byte) || (byte >= '0' && byte <= '9');
    };

    if (text.empty() || !is_start(text.front()) || !std::ranges::all_of(text.substr(1), is_body)) {
        diagnostics.error(
            type_error::export_abi,
            file,
            attr.span,
            std::format("`{}` is not a valid C identifier", text)
        );
        return std::nullopt;
    }

    return std::string(text);
}

}
