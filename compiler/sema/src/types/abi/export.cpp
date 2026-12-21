#include "types/abi/export.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "types/core/errors.hpp"
#include "types/print/print.hpp"

namespace mosaic::sema {

namespace {

bool scalar_kind(TypeKind kind) {
    return is_integer(kind) || is_float(kind) || kind == TypeKind::Bool || kind == TypeKind::Char;
}

}

namespace {

constexpr std::size_t max_export_depth = 64;

struct ExportProblem {
    std::string why;
    std::optional<DefId> plain_struct;
    bool ambiguous = false;
};

struct ExportName {
    std::string symbol;
    std::uint32_t unit = 0;
};

void note_plain_struct(ExportProblem& problem, DefId def) {
    if (!problem.plain_struct) {
        problem.plain_struct = def;
        return;
    }
    if (*problem.plain_struct != def) {
        problem.ambiguous = true;
    }
}

bool exportable_field(const Typed& typed, TypeRef type, ExportProblem& problem, std::size_t depth);

bool exportable_repr_struct(
    const Typed& typed,
    TypeRef type,
    ExportProblem& problem,
    std::size_t depth
);

bool exportable_value(
    const Typed& typed,
    const Package& package,
    const base::Interner& interner,
    TypeRef type,
    bool behind_pointer,
    ExportProblem& problem,
    std::size_t depth
);

bool exportable_enum_payload(
    const Typed& typed,
    const Package& package,
    const base::Interner& interner,
    TypeRef type,
    ExportProblem& problem,
    std::size_t depth
) {
    if (depth > max_export_depth) {
        problem.why = "the enum payload nests too deeply or is recursive";
        return false;
    }
    if (!type.valid()) {
        problem.why = "an enum payload type is unresolved";
        return false;
    }

    const auto unsupported = [&] {
        problem.why = std::format(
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
        if (exportable_value(typed, package, interner, type, false, problem, depth + 1)) {
            return true;
        }
        problem.why = std::format(
            "the enum payload pointer `{}` has no exported ABI lowering: {}",
            type_name(typed, package, interner, type),
            problem.why
        );
        return false;
    case TypeKind::Adt: {
        const DefId def = typed.types.adt_def(type);
        if (def == typed.prelude.option || def == typed.prelude.result) {
            problem.why = std::format(
                "the enum payload type `{}` is a nested `Option`/`Result`, which has no "
                "exported ABI lowering",
                type_name(typed, package, interner, type)
            );
            return false;
        }

        const AdtInfo* info = typed.adts.find(def);
        if (info == nullptr) {
            problem.why = std::format(
                "the enum payload type `{}` has no available layout",
                type_name(typed, package, interner, type)
            );
            return false;
        }
        if (info->is_enum) {
            problem.why = std::format(
                "the enum payload type `{}` is an enum, which has no exported ABI lowering "
                "inside another enum",
                type_name(typed, package, interner, type)
            );
            return false;
        }
        if (!exportable_repr_struct(typed, type, problem, depth + 1)) {
            problem.why = std::format(
                "the enum payload struct `{}` has no exported ABI lowering: {}",
                type_name(typed, package, interner, type),
                problem.why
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
            problem,
            depth + 1
        );
    default:
        return unsupported();
    }
}

bool exportable_payload(
    const Typed& typed,
    TypeRef type,
    ExportProblem& problem,
    std::size_t depth
) {
    if (depth > max_export_depth) {
        problem.why = "the type nests too deeply or is recursive";
        return false;
    }
    if (!type.valid()) {
        problem.why = "the payload type is unresolved";
        return false;
    }

    const TypeKind kind = typed.types.kind(type);
    if (scalar_kind(kind)) {
        return true;
    }

    if (kind != TypeKind::Adt) {
        problem.why =
            "only scalars and `@repr(C)` structs are supported as `Option`/`Result` payloads";
        return false;
    }

    const DefId def = typed.types.adt_def(type);
    if (def == typed.prelude.option || def == typed.prelude.result) {
        problem.why = "nested `Option`/`Result` payloads have no exported ABI lowering";
        return false;
    }

    const AdtInfo* info = typed.adts.find(def);
    if (info == nullptr || info->is_enum) {
        problem.why =
            "only scalars and `@repr(C)` structs are supported as `Option`/`Result` payloads";
        return false;
    }
    return exportable_repr_struct(typed, type, problem, depth + 1);
}

bool exportable_repr_struct(
    const Typed& typed,
    TypeRef type,
    ExportProblem& problem,
    std::size_t depth
) {
    const DefId def = typed.types.adt_def(type);
    const AdtInfo* info = typed.adts.find(def);
    if (info == nullptr || info->is_enum) {
        problem.why = "the struct layout is not available";
        return false;
    }
    if (info->is_union) {
        problem.why = "a union has no exported ABI lowering; pass a `raw<T>` instead";
        return false;
    }
    if (!info->repr_c) {
        problem.why = "a plain struct has no exported ABI lowering; add `@repr(C)`";
        note_plain_struct(problem, def);
        return false;
    }
    if (!typed.types.args(type).empty()) {
        problem.why = "generic structs have no exported ABI lowering";
        return false;
    }

    const std::span<const Payload> fields = typed.adts.fields(*info);
    if (fields.empty()) {
        problem.why = "an empty `@repr(C)` struct has no exported ABI lowering";
        return false;
    }

    for (const Payload& field : fields) {
        if (!exportable_field(typed, field.type, problem, depth + 1)) {
            return false;
        }
    }
    return true;
}

bool exportable_field(const Typed& typed, TypeRef type, ExportProblem& problem, std::size_t depth) {
    if (depth > max_export_depth) {
        problem.why = "the struct nests too deeply or is recursive";
        return false;
    }
    if (!type.valid()) {
        problem.why = "a field type is unresolved";
        return false;
    }

    const TypeKind kind = typed.types.kind(type);

    switch (kind) {
    case TypeKind::Array:
        return exportable_field(typed, typed.types.element(type), problem, depth + 1);
    case TypeKind::Raw:
    case TypeKind::Ref:
    case TypeKind::RefMut: {
        const TypeRef inner = typed.types.inner(type);
        if (kind == TypeKind::Raw && typed.types.kind(inner) == TypeKind::Void) {
            return true;
        }
        if (typed.types.kind(inner) == TypeKind::Array) {
            problem.why = "pointers to arrays have no exported ABI lowering";
            return false;
        }
        return exportable_field(typed, inner, problem, depth + 1);
    }
    case TypeKind::String:
    case TypeKind::StringView:
    case TypeKind::CStringView:
        problem.why =
            "string fields have no exported ABI lowering; store a `raw<...>` pointer instead";
        return false;
    case TypeKind::ByteView:
        problem.why =
            "byte view fields have no exported ABI lowering; store a `raw<...>` pointer instead";
        return false;
    case TypeKind::Slice:
    case TypeKind::SliceMut:
        problem.why = "slice fields have no exported ABI lowering";
        return false;
    case TypeKind::Adt: {
        const DefId def = typed.types.adt_def(type);
        if (def == typed.prelude.option) {
            problem.why = "`Option` fields have no exported ABI lowering";
            return false;
        }

        const AdtInfo* info = typed.adts.find(def);
        if (info == nullptr) {
            problem.why = "the struct layout is not available";
            return false;
        }
        if (info->is_enum) {
            problem.why = "enum fields have no exported ABI lowering yet";
            return false;
        }
        return exportable_repr_struct(typed, type, problem, depth + 1);
    }
    case TypeKind::Void:
    case TypeKind::Never:
        problem.why = "a field cannot have type `void`";
        return false;
    case TypeKind::Fn:
    case TypeKind::FnOnce:
    case TypeKind::Closure:
        problem.why = "function pointer fields have no exported ABI lowering";
        return false;
    case TypeKind::Distinct:
        return exportable_field(typed, TypeRef{typed.types.node(type).b}, problem, depth + 1);
    case TypeKind::Param:
    case TypeKind::SelfParam:
        problem.why = "exported structs cannot be generic";
        return false;
    case TypeKind::Error:
    case TypeKind::Infer:
        problem.why = "a field type is unresolved";
        return false;
    default:
        break;
    }

    if (scalar_kind(kind)) {
        return true;
    }

    problem.why = "the field type has no C representation";
    return false;
}

bool exportable_value(
    const Typed& typed,
    const Package& package,
    const base::Interner& interner,
    TypeRef type,
    bool behind_pointer,
    ExportProblem& problem,
    std::size_t depth
) {
    if (depth > max_export_depth) {
        problem.why = "the type nests too deeply or is recursive";
        return false;
    }
    if (!type.valid()) {
        problem.why = "the type is unresolved";
        return false;
    }

    const TypeKind kind = typed.types.kind(type);

    switch (kind) {
    case TypeKind::Void:
    case TypeKind::Never:
        problem.why = kind == TypeKind::Void ? "`void` is only valid as the return type"
                                             : "the never type has no C representation";
        return false;
    case TypeKind::String:
        problem.why = "owning `string` values stay on the Mosaic side; pass `string_view` or "
                      "`c_string_view`";
        return false;
    case TypeKind::StringView:
        if (behind_pointer) {
            problem.why = "a pointer to `string_view` cannot be lowered: the borrowed view is "
                          "passed by value";
            return false;
        }
        return true;
    case TypeKind::ByteView:
        if (behind_pointer) {
            problem.why = "a pointer to `byte_view` cannot be lowered: the borrowed view is "
                          "passed by value";
            return false;
        }
        return true;
    case TypeKind::CStringView:
        if (behind_pointer) {
            problem.why = "a pointer to `c_string_view` cannot be lowered: the internal value is a "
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
            problem,
            depth + 1
        );
    case TypeKind::Raw: {
        const TypeRef inner = typed.types.inner(type);
        if (typed.types.kind(inner) == TypeKind::Void) {
            return true;
        }
        return exportable_value(typed, package, interner, inner, true, problem, depth + 1);
    }
    case TypeKind::Slice:
    case TypeKind::SliceMut: {
        const TypeRef element = typed.types.element(type);
        if (!scalar_kind(typed.types.kind(element))) {
            problem.why = "slice elements must be integers, floats, `bool` or `char`";
            return false;
        }
        return true;
    }
    case TypeKind::Adt: {
        const DefId def = typed.types.adt_def(type);
        if (def == typed.prelude.option) {
            const std::span<const TypeRef> args = typed.types.args(type);
            if (args.size() != 1) {
                problem.why = "`Option` needs exactly one type argument";
                return false;
            }

            if (is_reference(typed.types.kind(args[0]))) {
                if (behind_pointer) {
                    problem.why =
                        "a pointer to `Option<&T>` cannot be lowered: the internal value is "
                        "a tagged struct, not a pointer";
                    return false;
                }
                return exportable_value(
                    typed,
                    package,
                    interner,
                    args[0],
                    true,
                    problem,
                    depth + 1
                );
            }

            if (behind_pointer) {
                problem.why = "a pointer to `Option<T>` cannot be lowered: the exported tag layout "
                              "differs from the internal layout";
                return false;
            }
            return exportable_payload(typed, args[0], problem, depth + 1);
        }

        if (def == typed.prelude.result) {
            const std::span<const TypeRef> args = typed.types.args(type);
            if (args.size() != 2) {
                problem.why = "`Result` needs exactly two type arguments";
                return false;
            }
            if (behind_pointer) {
                problem.why =
                    "a pointer to `Result<T, E>` cannot be lowered: the exported tag layout "
                    "differs from the internal layout";
                return false;
            }
            return exportable_payload(typed, args[0], problem, depth + 1) &&
                exportable_payload(typed, args[1], problem, depth + 1);
        }

        const AdtInfo* info = typed.adts.find(def);
        if (info == nullptr) {
            problem.why = "the type layout is not available";
            return false;
        }

        if (info->is_enum) {
            if (!typed.types.args(type).empty()) {
                problem.why = "generic enums have no exported ABI lowering";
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
                            problem,
                            depth + 1
                        )) {
                        return false;
                    }
                }
            }
            return true;
        }

        return exportable_repr_struct(typed, type, problem, depth + 1);
    }
    case TypeKind::Array:
        problem.why = "arrays have no exported ABI lowering; use a slice";
        return false;
    case TypeKind::Fn:
    case TypeKind::FnOnce:
    case TypeKind::Closure:
        problem.why = "function pointers and closures cannot cross the exported boundary yet";
        return false;
    case TypeKind::Distinct:
        return exportable_value(
            typed,
            package,
            interner,
            TypeRef{typed.types.node(type).b},
            behind_pointer,
            problem,
            depth + 1
        );
    case TypeKind::Param:
    case TypeKind::SelfParam:
        problem.why = "exported functions cannot be generic";
        return false;
    case TypeKind::Error:
    case TypeKind::Infer:
        problem.why = "the type is unresolved";
        return false;
    default:
        break;
    }

    if (scalar_kind(kind)) {
        return true;
    }

    problem.why = "the type has no C representation";
    return false;
}

bool needs_aggregate_conformance(const Typed& typed, TypeRef type) {
    if (!type.valid()) {
        return false;
    }
    const TypeKind kind = typed.types.kind(type);
    switch (kind) {
    case TypeKind::StringView:
    case TypeKind::ByteView:
    case TypeKind::Slice:
    case TypeKind::SliceMut:
        return true;
    case TypeKind::Ref:
    case TypeKind::RefMut:
    case TypeKind::Raw:
        return false;
    case TypeKind::Adt: {
        const DefId def = typed.types.adt_def(type);
        const std::span<const TypeRef> args = typed.types.args(type);
        if (def == typed.prelude.option && args.size() == 1) {
            const TypeKind payload = typed.types.kind(args[0]);
            return payload != TypeKind::Ref && payload != TypeKind::RefMut;
        }
        return true;
    }
    default:
        return false;
    }
}

bool exportable_type(
    const Typed& typed,
    const Package& package,
    const base::Interner& interner,
    TypeRef type,
    bool behind_pointer,
    ExportProblem& problem
) {
    return exportable_value(typed, package, interner, type, behind_pointer, problem, 0);
}

std::optional<base::Fix> repr_fix(const Package& package, const ExportProblem& problem) {
    if (!problem.plain_struct || problem.ambiguous) {
        return std::nullopt;
    }

    const DefId def = *problem.plain_struct;
    if (!def.valid() || def.value >= package.defs.size()) {
        return std::nullopt;
    }

    const Def& decl = package.defs[def];
    if (decl.unit >= package.units.size() || decl.span.empty()) {
        return std::nullopt;
    }

    return base::Fix{
        .description = "add @repr(C)",
        .edits = {
            base::FixEdit{
                .file = package.units[decl.unit].file,
                .span = base::Span{.start = decl.span.start, .end = decl.span.start},
                .text = "@repr(C)\n",
            },
        },
    };
}

}

void validate_exports(
    const Package& package,
    const Typed& typed,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    std::span<const ExportSite> sites,
    bool aggregate_abi_conformant
) {
    std::vector<ExportName> export_names;

    for (std::uint32_t index = 0; index < package.defs.size(); ++index) {
        const DefId id{index};
        const FnSig* sig = typed.sigs.fn(id);
        if (sig == nullptr || sig->export_name.empty()) {
            continue;
        }

        const Def& def = package.defs[id];
        const base::FileId file = package.units[def.unit].file;

        base::Span span;
        for (const ExportSite& site : sites) {
            if (site.def == id) {
                span = site.span;
                break;
            }
        }

        bool ok = true;

        const std::span<const TypeRef> params = typed.types.args(sig->type);
        for (std::size_t param = 0; param < params.size(); ++param) {
            ExportProblem problem;
            if (exportable_type(typed, package, interner, params[param], false, problem)) {
                if (!aggregate_abi_conformant &&
                    needs_aggregate_conformance(typed, params[param])) {
                    diagnostics.error(
                        type_error::export_abi,
                        file,
                        span,
                        std::format(
                            "cannot export `{}`: parameter {} has aggregate by-value type `{}` and "
                            "this target has no ABI conformance test; pass a pointer or opaque "
                            "handle instead",
                            sig->export_name,
                            param + 1,
                            type_name(typed, package, interner, params[param])
                        )
                    );
                    ok = false;
                }
                continue;
            }

            diagnostics.error(
                type_error::export_abi,
                file,
                span,
                std::format(
                    "cannot export `{}`: parameter {} has type `{}` and {}",
                    sig->export_name,
                    param + 1,
                    type_name(typed, package, interner, params[param]),
                    problem.why
                ),
                repr_fix(package, problem)
            );
            ok = false;
        }

        const TypeRef ret = typed.types.ret(sig->type);
        ExportProblem ret_problem;
        if (typed.types.kind(ret) != TypeKind::Void &&
            !exportable_type(typed, package, interner, ret, false, ret_problem)) {
            diagnostics.error(
                type_error::export_abi,
                file,
                span,
                std::format(
                    "cannot export `{}`: the return type `{}` {}",
                    sig->export_name,
                    type_name(typed, package, interner, ret),
                    ret_problem.why
                ),
                repr_fix(package, ret_problem)
            );
            ok = false;
        } else if (
            typed.types.kind(ret) != TypeKind::Void && !aggregate_abi_conformant &&
            needs_aggregate_conformance(typed, ret)
        ) {
            diagnostics.error(
                type_error::export_abi,
                file,
                span,
                std::format(
                    "cannot export `{}`: the return type `{}` is an aggregate passed by value and "
                    "this target has no ABI conformance test; return a pointer or opaque handle "
                    "instead",
                    sig->export_name,
                    type_name(typed, package, interner, ret)
                )
            );
            ok = false;
        }

        if (!ok) {
            continue;
        }

        const auto duplicate = std::ranges::find_if(export_names, [&](const ExportName& name) {
            return name.unit == def.unit && name.symbol == sig->export_name;
        });
        if (duplicate != export_names.end()) {
            diagnostics.error(
                type_error::export_abi,
                file,
                span,
                std::format(
                    "the C symbol `{}` is already exported by another function",
                    sig->export_name
                )
            );
            continue;
        }

        export_names.push_back(
            ExportName{
                .symbol = sig->export_name,
                .unit = def.unit,
            }
        );
    }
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
