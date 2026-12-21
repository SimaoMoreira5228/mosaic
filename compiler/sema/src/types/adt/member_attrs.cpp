#include "types/adt/member_attrs.hpp"

#include <format>
#include <span>
#include <variant>

#include "types/core/errors.hpp"

namespace mosaic::sema {

std::string_view deprecated_member_reason(
    const front::Ast& ast,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    base::FileId file,
    front::List<front::Attr> attrs,
    std::string_view owner
) {
    std::string_view reason;

    for (const front::Attr& attr : ast.attrs[attrs]) {
        if (!front::unqualified_attr(ast, attr)) {
            continue;
        }
        const std::string_view name = interner.resolve(attr.name);
        if (name != "deprecated") {
            diagnostics.error(
                type_error::attribute,
                file,
                attr.span,
                std::format("unknown attribute `@{}` on a {}", name, owner)
            );
            continue;
        }

        const std::span<const front::ExprId> args = ast.expr_lists[attr.args];
        const auto* literal =
            args.size() == 1 ? std::get_if<front::LiteralExpr>(&ast.exprs[args[0]].data) : nullptr;

        if (literal == nullptr || literal->literal.kind != front::LiteralKind::String) {
            diagnostics.error(
                type_error::attribute,
                file,
                attr.span,
                "`@deprecated` takes exactly one string argument"
            );
            continue;
        }

        reason = ast.strings[literal->literal.bytes()];
    }

    return reason;
}

}
