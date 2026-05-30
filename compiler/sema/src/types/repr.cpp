#include "types/repr.hpp"

#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <variant>

#include "types/errors.hpp"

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

}

void apply(
    AdtInfo* info,
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Def& def,
    bool is_enum
) {
    const front::Ast& ast = package.ast(def.unit);
    const front::Item& item = ast.items[def.item];
    const base::FileId file = package.units[def.unit].file;

    for (const front::Attr& attr : ast.attrs[item.attrs]) {
        if (interner.resolve(attr.name) != "repr") {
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

        if (is_enum) {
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
            continue;
        }

        if (layout != "C" && layout != "union") {
            diagnostics.error(
                type_error::repr,
                file,
                ast.exprs[args[0]].span,
                "only `@repr(C)` and `@repr(union)` are supported"
            );
            continue;
        }

        if (info == nullptr) {
            continue;
        }

        if (info->repr_c || info->is_union) {
            const bool duplicate =
                (layout == "C" && info->repr_c) || (layout == "union" && info->is_union);
            diagnostics.error(
                type_error::repr,
                file,
                attr.span,
                duplicate ? std::format("duplicate `@repr({})`", layout)
                          : "`@repr(C)` and `@repr(union)` are mutually exclusive"
            );
            continue;
        }

        info->is_union = layout == "union";
        info->repr_c = layout == "C";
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
