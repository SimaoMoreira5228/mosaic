#include <format>
#include <span>

#include "check/body/checker.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

TypeRef BodyChecker::check_view_parts(
    std::string_view name,
    base::Span span,
    std::span<const front::ExprId> args
) {
    require_unsafe(span, "constructing a view from raw parts");

    if (args.size() != 2) {
        error(type_error::arity, span, std::format("`{}` takes two arguments", name));
        check_args_only(args);
        return primitive(TypeKind::Error);
    }

    const TypeRef pointer = types_.underlying(infer_.resolve(check_expr(args[0])));
    const TypeNode pointer_node = types_.node(pointer);
    const bool raw_u8 = pointer_node.kind == TypeKind::Raw &&
        infer_.resolve(TypeRef{pointer_node.a}) == primitive(TypeKind::U8);
    if (!raw_u8) {
        error(
            type_error::mismatch,
            span_of(args[0]),
            std::format("`{}` needs a `raw<u8>` pointer, found `{}`", name, show(pointer))
        );
    }

    const TypeRef length = check_expr(args[1]);
    static_cast<void>(coerce(length, primitive(TypeKind::Usize), span_of(args[1])));

    return primitive(name == "string_view_from_parts" ? TypeKind::StringView : TypeKind::ByteView);
}

}
