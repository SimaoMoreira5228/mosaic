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

TypeRef BodyChecker::check_slice_parts(
    std::string_view name,
    base::Span span,
    std::span<const front::ExprId> args
) {
    require_unsafe(span, "constructing a slice from raw parts");

    if (args.size() != 2) {
        error(type_error::arity, span, std::format("`{}` takes two arguments", name));
        check_args_only(args);
        return primitive(TypeKind::Error);
    }

    const bool is_mut = name == "slice_mut_from_parts";
    const TypeRef pointer = types_.underlying(infer_.resolve(check_expr(args[0])));
    const TypeNode pointer_node = types_.node(pointer);
    const bool is_raw = pointer_node.kind == TypeKind::Raw;
    if (!is_raw) {
        error(
            type_error::mismatch,
            span_of(args[0]),
            std::format("`{}` needs a `raw<T>` pointer, found `{}`", name, show(pointer))
        );
    }

    const TypeRef length = check_expr(args[1]);
    static_cast<void>(coerce(length, primitive(TypeKind::Usize), span_of(args[1])));

    if (!is_raw) {
        return primitive(TypeKind::Error);
    }
    return types_.slice(infer_.resolve(TypeRef{pointer_node.a}), is_mut);
}

TypeRef BodyChecker::check_c_string_raw(
    std::string_view name,
    base::Span span,
    std::span<const front::ExprId> args
) {
    const bool from_raw = name == "c_string_view_from_raw";
    if (from_raw) {
        require_unsafe(span, "constructing a C string view from a raw pointer");
    }

    if (args.size() != 1) {
        error(type_error::arity, span, std::format("`{}` takes one argument", name));
        check_args_only(args);
        return from_raw ? primitive(TypeKind::CStringView) : types_.raw(primitive(TypeKind::CChar));
    }

    const TypeRef argument = types_.underlying(infer_.resolve(check_expr(args[0])));
    const TypeNode node = types_.node(argument);

    if (from_raw) {
        const bool raw_c_char = node.kind == TypeKind::Raw &&
            infer_.resolve(TypeRef{node.a}) == primitive(TypeKind::CChar);
        if (!raw_c_char) {
            error(
                type_error::mismatch,
                span_of(args[0]),
                std::format("`{}` needs a `raw<c_char>` pointer, found `{}`", name, show(argument))
            );
        }
        return primitive(TypeKind::CStringView);
    }

    if (node.kind != TypeKind::CStringView) {
        error(
            type_error::mismatch,
            span_of(args[0]),
            std::format("`{}` needs a `c_string_view`, found `{}`", name, show(argument))
        );
    }
    return types_.raw(primitive(TypeKind::CChar));
}

}
