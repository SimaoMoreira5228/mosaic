#include "types/adt/repr.hpp"

#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <variant>

#include "types/core/errors.hpp"

namespace mosaic::sema::repr {

namespace {

std::optional<TypeKind> enum_tag_kind(std::string_view name) {
    if (name == "u8") {
        return TypeKind::U8;
    }
    if (name == "u16") {
        return TypeKind::U16;
    }
    if (name == "u32") {
        return TypeKind::U32;
    }
    if (name == "u64") {
        return TypeKind::U64;
    }
    if (name == "i8") {
        return TypeKind::I8;
    }
    if (name == "i16") {
        return TypeKind::I16;
    }
    if (name == "i32") {
        return TypeKind::I32;
    }
    if (name == "i64") {
        return TypeKind::I64;
    }
    return std::nullopt;
}

std::string_view tag_kind_name(TypeKind kind) {
    switch (kind) {
    case TypeKind::U8:
        return "u8";
    case TypeKind::U16:
        return "u16";
    case TypeKind::U32:
        return "u32";
    case TypeKind::U64:
        return "u64";
    case TypeKind::I8:
        return "i8";
    case TypeKind::I16:
        return "i16";
    case TypeKind::I32:
        return "i32";
    case TypeKind::I64:
        return "i64";
    default:
        return "i32";
    }
}

std::uint64_t tag_variant_limit(TypeKind kind) {
    const unsigned bits = integer_bits(kind);
    if (is_signed(kind)) {
        return std::uint64_t{1} << (bits - 1);
    }
    if (bits >= 64) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return std::uint64_t{1} << bits;
}

struct LayoutSpec {
    bool repr_c = false;
    bool is_union = false;
    bool packed = false;
    std::uint32_t align = 0;
    bool c_seen = false;
    bool union_seen = false;
    bool packed_seen = false;
    bool align_seen = false;
    base::Span packed_span{};
    base::Span align_span{};
};

bool read_align_value(
    const front::Ast& ast,
    const base::Interner& interner,
    front::ExprId arg,
    std::uint32_t& out
) {
    const auto* call = std::get_if<front::CallExpr>(&ast.exprs[arg].data);
    if (call == nullptr) {
        return false;
    }

    const auto* callee = std::get_if<front::NameExpr>(&ast.exprs[call->callee].data);
    if (callee == nullptr || interner.resolve(callee->name) != "align") {
        return false;
    }

    const std::span<const front::ExprId> args = ast.expr_lists[call->args];
    if (args.size() != 1) {
        return false;
    }

    const auto* literal = std::get_if<front::LiteralExpr>(&ast.exprs[args[0]].data);
    if (literal == nullptr || literal->literal.kind != front::LiteralKind::Integer) {
        return false;
    }

    const std::uint64_t value = literal->literal.integer();
    if (value == 0 || value > std::numeric_limits<std::uint32_t>::max() ||
        (value & (value - 1)) != 0) {
        return false;
    }

    out = static_cast<std::uint32_t>(value);
    return true;
}

void apply_struct(
    AdtInfo* info,
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Def& def
) {
    const front::Ast& ast = package.ast(def.unit);
    const front::Item& item = ast.items[def.item];
    const base::FileId file = package.units[def.unit].file;

    LayoutSpec spec;
    bool ok = true;

    for (const front::Attr& attr : ast.attrs[item.attrs]) {
        if (!front::unqualified_attr(ast, attr) || interner.resolve(attr.name) != "repr") {
            continue;
        }

        const std::span<const front::ExprId> args = ast.expr_lists[attr.args];
        if (args.empty()) {
            diagnostics.error(
                type_error::repr,
                file,
                attr.span,
                "`@repr` needs at least one argument on a struct"
            );
            ok = false;
            continue;
        }

        for (const front::ExprId arg : args) {
            const base::Span span = ast.exprs[arg].span;

            if (const auto* name = std::get_if<front::NameExpr>(&ast.exprs[arg].data)) {
                const std::string_view layout = interner.resolve(name->name);

                if (layout == "C") {
                    if (spec.c_seen) {
                        diagnostics.error(type_error::repr, file, span, "duplicate `@repr(C)`");
                        ok = false;
                        continue;
                    }
                    spec.c_seen = true;
                    spec.repr_c = true;
                    continue;
                }

                if (layout == "union") {
                    if (spec.union_seen) {
                        diagnostics.error(type_error::repr, file, span, "duplicate `@repr(union)`");
                        ok = false;
                        continue;
                    }
                    spec.union_seen = true;
                    spec.is_union = true;
                    continue;
                }

                if (layout == "packed") {
                    if (spec.packed_seen) {
                        diagnostics
                            .error(type_error::repr, file, span, "duplicate `@repr(packed)`");
                        ok = false;
                        continue;
                    }
                    spec.packed_seen = true;
                    spec.packed = true;
                    spec.packed_span = span;
                    continue;
                }

                diagnostics.error(
                    type_error::repr,
                    file,
                    span,
                    std::format(
                        "unknown `@repr` argument `{}`; expected `C`, `union`, `packed` or "
                        "`align(N)`",
                        layout
                    )
                );
                ok = false;
                continue;
            }

            std::uint32_t align = 0;
            if (read_align_value(ast, interner, arg, align)) {
                if (spec.align_seen) {
                    diagnostics
                        .error(type_error::repr, file, span, "duplicate `@repr(align(...))`");
                    ok = false;
                    continue;
                }
                spec.align_seen = true;
                spec.align = align;
                spec.align_span = span;
                continue;
            }

            diagnostics.error(
                type_error::repr,
                file,
                span,
                "`@repr(align(N))` needs one integer literal that is a power of two and at "
                "least 1"
            );
            ok = false;
        }
    }

    if (spec.repr_c && spec.is_union) {
        diagnostics.error(
            type_error::repr,
            file,
            item.span,
            "`@repr(C)` and `@repr(union)` are mutually exclusive"
        );
        ok = false;
    }

    if ((spec.packed || spec.align_seen) && !spec.repr_c) {
        diagnostics.error(
            type_error::repr,
            file,
            spec.packed ? spec.packed_span : spec.align_span,
            "`packed` and `align(N)` require an explicit `@repr(C)` layout"
        );
        ok = false;
    }

    if (!ok || info == nullptr) {
        return;
    }

    info->repr_c = spec.repr_c;
    info->is_union = spec.is_union;
    info->packed = spec.packed;
    info->align = spec.align;
}

}

void apply(
    AdtInfo* info,
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Def& def,
    bool is_enum
) {
    if (!is_enum) {
        apply_struct(info, package, interner, diagnostics, def);
        return;
    }

    const front::Ast& ast = package.ast(def.unit);
    const front::Item& item = ast.items[def.item];
    const base::FileId file = package.units[def.unit].file;

    for (const front::Attr& attr : ast.attrs[item.attrs]) {
        if (!front::unqualified_attr(ast, attr) || interner.resolve(attr.name) != "repr") {
            continue;
        }

        const std::span<const front::ExprId> args = ast.expr_lists[attr.args];
        if (args.size() != 1) {
            diagnostics
                .error(type_error::repr, file, attr.span, "`@repr` needs exactly one argument");
            continue;
        }

        const auto* name = std::get_if<front::NameExpr>(&ast.exprs[args[0]].data);
        const std::string_view layout =
            name != nullptr ? interner.resolve(name->name) : std::string_view{};

        if (layout == "C") {
            diagnostics.error(
                type_error::repr,
                file,
                ast.exprs[args[0]].span,
                "`@repr(C)` is not supported on an enum: the width of a C enum is "
                "target-dependent; use an explicit integer repr such as `@repr(u8)` or "
                "`@repr(i32)`"
            );
            continue;
        }

        const std::optional<TypeKind> tag = enum_tag_kind(layout);
        if (!tag) {
            diagnostics.error(
                type_error::repr,
                file,
                ast.exprs[args[0]].span,
                "`@repr` on an enum needs one of `u8`, `u16`, `u32`, `u64`, `i8`, "
                "`i16`, `i32` or `i64`"
            );
            continue;
        }

        if (info == nullptr) {
            continue;
        }

        if (info->tag_set) {
            diagnostics.error(
                type_error::repr,
                file,
                attr.span,
                "`@repr` may only be declared once on an enum"
            );
            continue;
        }

        info->tag = *tag;
        info->tag_set = true;
    }
}

void validate_tag_range(
    const AdtInfo* info,
    const Package& package,
    base::Diagnostics& diagnostics,
    const Def& def
) {
    if (info == nullptr || !info->is_enum || info->count == 0) {
        return;
    }

    const std::uint64_t limit = tag_variant_limit(info->tag);
    if (info->count <= limit) {
        return;
    }

    diagnostics.error(
        type_error::repr,
        package.units[def.unit].file,
        package.ast(def.unit).items[def.item].span,
        std::format(
            "`@repr({})` cannot hold {} variants; the largest variant index must fit in the "
            "declared integer type",
            tag_kind_name(info->tag),
            info->count
        )
    );
}

}
