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

namespace {

constexpr std::size_t max_export_depth = 64;

bool exportable_field(const Typed& typed, TypeRef type, std::string& why, std::size_t depth);

bool exportable_repr_struct(const Typed& typed, TypeRef type, std::string& why, std::size_t depth);

bool exportable_value(
    const Typed& typed,
    const Package& package,
    const base::Interner& interner,
    TypeRef type,
    bool behind_pointer,
    std::string& why,
    std::size_t depth
);

bool exportable_enum_payload(
    const Typed& typed,
    const Package& package,
    const base::Interner& interner,
    TypeRef type,
    std::string& why,
    std::size_t depth
) {
    if (depth > max_export_depth) {
        why = "the enum payload nests too deeply or is recursive";
        return false;
    }
    if (!type.valid()) {
        why = "an enum payload type is unresolved";
        return false;
    }

    const auto unsupported = [&] {
        why = std::format(
            "the enum payload type `{}` has no exported ABI lowering; enum payloads must be "
            "scalars, pointers or `@repr(C)` structs",
            type_name(typed, package, interner, type)
        );
        return false;
    };

    const TypeKind kind = typed.types.kind(type);
    if (scalar_kind(kind)) {
        return true;
    }

    switch (kind) {
    case TypeKind::Ref:
    case TypeKind::RefMut:
    case TypeKind::Raw:
        if (exportable_value(typed, package, interner, type, false, why, depth + 1)) {
            return true;
        }
        why = std::format(
            "the enum payload pointer `{}` has no exported ABI lowering: {}",
            type_name(typed, package, interner, type),
            why
        );
        return false;
    case TypeKind::Adt: {
        const DefId def = typed.types.adt_def(type);
        if (def == typed.prelude.option || def == typed.prelude.result) {
            why = std::format(
                "the enum payload type `{}` is a nested `Option`/`Result`, which has no "
                "exported ABI lowering",
                type_name(typed, package, interner, type)
            );
            return false;
        }

        const AdtInfo* info = typed.adts.find(def);
        if (info == nullptr) {
            why = std::format(
                "the enum payload type `{}` has no available layout",
                type_name(typed, package, interner, type)
            );
            return false;
        }
        if (info->is_enum) {
            why = std::format(
                "the enum payload type `{}` is an enum, which has no exported ABI lowering "
                "inside another enum",
                type_name(typed, package, interner, type)
            );
            return false;
        }
        if (!exportable_repr_struct(typed, type, why, depth + 1)) {
            why = std::format(
                "the enum payload struct `{}` has no exported ABI lowering: {}",
                type_name(typed, package, interner, type),
                why
            );
            return false;
        }
        return true;
    }
    case TypeKind::Distinct:
        return exportable_enum_payload(
            typed,
            package,
            interner,
            TypeRef{typed.types.node(type).b},
            why,
            depth + 1
        );
    default:
        return unsupported();
    }
}

bool exportable_payload(const Typed& typed, TypeRef type, std::string& why, std::size_t depth) {
    if (depth > max_export_depth) {
        why = "the type nests too deeply or is recursive";
        return false;
    }
    if (!type.valid()) {
        why = "the payload type is unresolved";
        return false;
    }

    const TypeKind kind = typed.types.kind(type);
    if (scalar_kind(kind)) {
        return true;
    }

    if (kind != TypeKind::Adt) {
        why = "only scalars and `@repr(C)` structs are supported as `Option`/`Result` payloads";
        return false;
    }

    const DefId def = typed.types.adt_def(type);
    if (def == typed.prelude.option || def == typed.prelude.result) {
        why = "nested `Option`/`Result` payloads have no exported ABI lowering";
        return false;
    }

    const AdtInfo* info = typed.adts.find(def);
    if (info == nullptr || info->is_enum) {
        why = "only scalars and `@repr(C)` structs are supported as `Option`/`Result` payloads";
        return false;
    }
    return exportable_repr_struct(typed, type, why, depth + 1);
}

bool exportable_repr_struct(const Typed& typed, TypeRef type, std::string& why, std::size_t depth) {
    const DefId def = typed.types.adt_def(type);
    const AdtInfo* info = typed.adts.find(def);
    if (info == nullptr || info->is_enum) {
        why = "the struct layout is not available";
        return false;
    }
    if (info->is_union) {
        why = "a union has no exported ABI lowering; pass a `raw<T>` instead";
        return false;
    }
    if (!info->repr_c) {
        why = "a plain struct has no exported ABI lowering; add `@repr(C)`";
        return false;
    }
    if (!typed.types.args(type).empty()) {
        why = "generic structs have no exported ABI lowering";
        return false;
    }

    const std::span<const Payload> fields = typed.adts.fields(*info);
    if (fields.empty()) {
        why = "an empty `@repr(C)` struct has no exported ABI lowering";
        return false;
    }

    for (const Payload& field : fields) {
        if (!exportable_field(typed, field.type, why, depth + 1)) {
            return false;
        }
    }
    return true;
}

bool exportable_field(const Typed& typed, TypeRef type, std::string& why, std::size_t depth) {
    if (depth > max_export_depth) {
        why = "the struct nests too deeply or is recursive";
        return false;
    }
    if (!type.valid()) {
        why = "a field type is unresolved";
        return false;
    }

    const TypeKind kind = typed.types.kind(type);

    switch (kind) {
    case TypeKind::Array:
        return exportable_field(typed, typed.types.element(type), why, depth + 1);
    case TypeKind::Raw:
    case TypeKind::Ref:
    case TypeKind::RefMut: {
        const TypeRef inner = typed.types.inner(type);
        if (kind == TypeKind::Raw && typed.types.kind(inner) == TypeKind::Void) {
            return true;
        }
        if (typed.types.kind(inner) == TypeKind::Array) {
            why = "pointers to arrays have no exported ABI lowering";
            return false;
        }
        return exportable_field(typed, inner, why, depth + 1);
    }
    case TypeKind::String:
    case TypeKind::StringView:
    case TypeKind::CStringView:
        why = "string fields have no exported ABI lowering; store a `raw<...>` pointer instead";
        return false;
    case TypeKind::Slice:
    case TypeKind::SliceMut:
        why = "slice fields have no exported ABI lowering";
        return false;
    case TypeKind::Adt: {
        const DefId def = typed.types.adt_def(type);
        if (def == typed.prelude.option) {
            why = "`Option` fields have no exported ABI lowering";
            return false;
        }

        const AdtInfo* info = typed.adts.find(def);
        if (info == nullptr) {
            why = "the struct layout is not available";
            return false;
        }
        if (info->is_enum) {
            why = "enum fields have no exported ABI lowering yet";
            return false;
        }
        return exportable_repr_struct(typed, type, why, depth + 1);
    }
    case TypeKind::Void:
    case TypeKind::Never:
        why = "a field cannot have type `void`";
        return false;
    case TypeKind::Fn:
    case TypeKind::Closure:
        why = "function pointer fields have no exported ABI lowering";
        return false;
    case TypeKind::Distinct:
        return exportable_field(typed, TypeRef{typed.types.node(type).b}, why, depth + 1);
    case TypeKind::Param:
    case TypeKind::SelfParam:
        why = "exported structs cannot be generic";
        return false;
    case TypeKind::Error:
    case TypeKind::Infer:
        why = "a field type is unresolved";
        return false;
    default:
        break;
    }

    if (scalar_kind(kind)) {
        return true;
    }

    why = "the field type has no C representation";
    return false;
}

bool exportable_value(
    const Typed& typed,
    const Package& package,
    const base::Interner& interner,
    TypeRef type,
    bool behind_pointer,
    std::string& why,
    std::size_t depth
) {
    if (depth > max_export_depth) {
        why = "the type nests too deeply or is recursive";
        return false;
    }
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
        return exportable_value(
            typed,
            package,
            interner,
            typed.types.inner(type),
            true,
            why,
            depth + 1
        );
    case TypeKind::Raw: {
        const TypeRef inner = typed.types.inner(type);
        if (typed.types.kind(inner) == TypeKind::Void) {
            return true;
        }
        return exportable_value(typed, package, interner, inner, true, why, depth + 1);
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
            if (args.size() != 1) {
                why = "`Option` needs exactly one type argument";
                return false;
            }

            if (is_reference(typed.types.kind(args[0]))) {
                if (behind_pointer) {
                    why = "a pointer to `Option<&T>` cannot be lowered: the internal value is "
                          "a tagged struct, not a pointer";
                    return false;
                }
                return exportable_value(typed, package, interner, args[0], true, why, depth + 1);
            }

            if (behind_pointer) {
                why = "a pointer to `Option<T>` cannot be lowered: the exported tag layout "
                      "differs from the internal layout";
                return false;
            }
            return exportable_payload(typed, args[0], why, depth + 1);
        }

        if (def == typed.prelude.result) {
            const std::span<const TypeRef> args = typed.types.args(type);
            if (args.size() != 2) {
                why = "`Result` needs exactly two type arguments";
                return false;
            }
            if (behind_pointer) {
                why = "a pointer to `Result<T, E>` cannot be lowered: the exported tag layout "
                      "differs from the internal layout";
                return false;
            }
            return exportable_payload(typed, args[0], why, depth + 1) &&
                exportable_payload(typed, args[1], why, depth + 1);
        }

        const AdtInfo* info = typed.adts.find(def);
        if (info == nullptr) {
            why = "the type layout is not available";
            return false;
        }

        if (info->is_enum) {
            if (!typed.types.args(type).empty()) {
                why = "generic enums have no exported ABI lowering";
                return false;
            }

            bool has_payload = false;
            for (const VariantInfo& variant : typed.adts.variants_of(*info)) {
                if (variant.count != 0) {
                    has_payload = true;
                    break;
                }
            }
            if (!has_payload) {
                return true;
            }

            for (const VariantInfo& variant : typed.adts.variants_of(*info)) {
                for (const Payload& payload : typed.adts.payload(variant)) {
                    if (!exportable_enum_payload(
                            typed,
                            package,
                            interner,
                            payload.type,
                            why,
                            depth + 1
                        )) {
                        return false;
                    }
                }
            }
            return true;
        }

        return exportable_repr_struct(typed, type, why, depth + 1);
    }
    case TypeKind::Array:
        why = "arrays have no exported ABI lowering; use a slice";
        return false;
    case TypeKind::Fn:
    case TypeKind::Closure:
        why = "function pointers and closures cannot cross the exported boundary yet";
        return false;
    case TypeKind::Distinct:
        return exportable_value(
            typed,
            package,
            interner,
            TypeRef{typed.types.node(type).b},
            behind_pointer,
            why,
            depth + 1
        );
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

}

bool exportable_type(
    const Typed& typed,
    const Package& package,
    const base::Interner& interner,
    TypeRef type,
    bool behind_pointer,
    std::string& why
) {
    return exportable_value(typed, package, interner, type, behind_pointer, why, 0);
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
