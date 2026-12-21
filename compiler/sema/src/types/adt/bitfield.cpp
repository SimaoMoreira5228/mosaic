#include "types/adt/bitfield.hpp"

#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <variant>

#include "types/core/errors.hpp"

namespace mosaic::sema {

namespace {

std::optional<std::uint64_t> integer_argument(const front::Ast& ast, front::ExprId id) {
    const auto* literal = std::get_if<front::LiteralExpr>(&ast.exprs[id].data);
    if (literal == nullptr || literal->literal.kind != front::LiteralKind::Integer) {
        return std::nullopt;
    }
    return literal->literal.integer();
}

}

std::optional<BitfieldAccess> decode_bitfield(
    const front::Ast& ast,
    base::Diagnostics& diagnostics,
    base::FileId file,
    const front::Attr& attr,
    bool has_body
) {
    if (has_body) {
        diagnostics.error(
            type_error::bitfield,
            file,
            attr.span,
            "`@bitfield` is only allowed on a bodyless function"
        );
        return std::nullopt;
    }

    const std::span<const front::ExprId> args = ast.expr_lists[attr.args];
    if (args.size() != 3 && args.size() != 4) {
        diagnostics.error(
            type_error::bitfield,
            file,
            attr.span,
            "`@bitfield` needs offset, width, signed and an optional field name"
        );
        return std::nullopt;
    }

    const std::optional<std::uint64_t> offset = integer_argument(ast, args[0]);
    const std::optional<std::uint64_t> width = integer_argument(ast, args[1]);
    const std::optional<std::uint64_t> is_signed = integer_argument(ast, args[2]);

    if (!offset) {
        diagnostics.error(
            type_error::bitfield,
            file,
            ast.exprs[args[0]].span,
            "the bitfield offset must be a non-negative integer literal"
        );
        return std::nullopt;
    }
    if (!width) {
        diagnostics.error(
            type_error::bitfield,
            file,
            ast.exprs[args[1]].span,
            "the bitfield width must be a non-negative integer literal"
        );
        return std::nullopt;
    }
    if (!is_signed) {
        diagnostics.error(
            type_error::bitfield,
            file,
            ast.exprs[args[2]].span,
            "the bitfield signed flag must be `0` or `1`"
        );
        return std::nullopt;
    }

    if (*width == 0 || *width > 64) {
        diagnostics.error(
            type_error::bitfield,
            file,
            ast.exprs[args[1]].span,
            std::format("the bitfield width must be between 1 and 64, found {}", *width)
        );
        return std::nullopt;
    }
    if (*is_signed > 1) {
        diagnostics.error(
            type_error::bitfield,
            file,
            ast.exprs[args[2]].span,
            std::format("the bitfield signed flag must be `0` or `1`, found {}", *is_signed)
        );
        return std::nullopt;
    }
    if (*offset > 0x7FFFFFFFULL) {
        diagnostics.error(
            type_error::bitfield,
            file,
            ast.exprs[args[0]].span,
            "the bitfield offset is too large"
        );
        return std::nullopt;
    }

    std::string field_name;
    if (args.size() == 4) {
        const auto* literal = std::get_if<front::LiteralExpr>(&ast.exprs[args[3]].data);
        if (literal == nullptr || literal->literal.kind != front::LiteralKind::String) {
            diagnostics.error(
                type_error::bitfield,
                file,
                ast.exprs[args[3]].span,
                "the bitfield field name must be a string literal"
            );
            return std::nullopt;
        }
        field_name = std::string(ast.strings[literal->literal.bytes()]);
    }

    return BitfieldAccess{
        .offset = static_cast<std::uint32_t>(*offset),
        .width = static_cast<std::uint32_t>(*width),
        .is_signed = *is_signed != 0,
        .name = std::move(field_name),
    };
}

}
