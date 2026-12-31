#include <array>
#include <format>
#include <span>
#include <variant>

#include "check/body/checker.hpp"
#include "report/report.hpp"
#include "types/adt/detached.hpp"
#include "types/core/errors.hpp"
#include "types/print/print.hpp"

namespace mosaic::sema {

namespace {

bool is_printable(TypeKind kind) {
    return is_numeric(kind) || kind == TypeKind::Bool || kind == TypeKind::Char ||
        kind == TypeKind::String || kind == TypeKind::StringView || kind == TypeKind::Error ||
        kind == TypeKind::Param || kind == TypeKind::Infer;
}

}

TypeRef BodyChecker::check_intrinsic(
    DefId def,
    base::Span span,
    std::span<const front::ExprId> args,
    front::List<front::TypeId> generics
) {
    const std::string_view name = text(package_.defs[def].name);

    if (name == "move" && args.size() == 1) {
        return check_expr(args[0]);
    }

    if (name == "abandon_unchecked") {
        require_unsafe(span, "abandoning a value");
        if (args.size() != 1) {
            check_args_only(args);
            error(type_error::arity, span, "`abandon_unchecked` takes one value");
            return primitive(TypeKind::Void);
        }
        static_cast<void>(check_expr(args[0]));
        return primitive(TypeKind::Void);
    }

    if (name == "size_of" || name == "align_of") {
        const auto types = ast().type_lists[generics];
        check_args_only(args);

        if (args.size() != 0 || types.size() != 1) {
            error(
                type_error::arity,
                span,
                std::format("`{}` takes exactly one type argument and no values", name)
            );
            return primitive(TypeKind::Usize);
        }

        static_cast<void>(out_.ast_types[types[0].value]);
        return primitive(TypeKind::Usize);
    }

    if (name.starts_with("ptr_")) {
        return check_pointer_memory(name, span, args);
    }

    if (name == "sqrt_f64" && args.size() == 1) {
        const TypeRef value = check_expr(args[0]);
        static_cast<void>(coerce(value, primitive(TypeKind::F64), span_of(args[0])));
        return primitive(TypeKind::F64);
    }

    if (name == "string_view_from_parts" || name == "byte_view_from_parts") {
        return check_view_parts(name, span, args);
    }

    if (name == "slice_from_parts" || name == "slice_mut_from_parts") {
        return check_slice_parts(name, span, args);
    }

    if (name == "c_string_view_from_raw" || name == "c_string_view_as_raw") {
        return check_c_string_raw(name, span, args);
    }

    if (name.starts_with("thread_") || name.starts_with("channel_")) {
        const ModuleId module = package_.unit_modules[unit_];
        const std::string_view module_path = ctx_.interner.resolve(package_.modules[module].path);
        const bool thread = name.starts_with("thread_");
        const bool allowed =
            thread ? module_path == "std.thread" : module_path == "std.sync.channel";
        if (!allowed) {
            check_args_only(args);
            error(
                type_error::private_member,
                span,
                std::format(
                    "`{}` is internal to `{}`",
                    name,
                    thread ? "std.thread" : "std.sync.channel"
                )
            );
            return primitive(TypeKind::Error);
        }

        const auto generic_types = ast().type_lists[generics];
        const auto generic_at = [&](std::size_t index) -> TypeRef {
            if (index >= generic_types.size()) {
                return primitive(TypeKind::Error);
            }
            return out_.ast_types[generic_types[index].value];
        };
        const auto detached = [&](TypeRef type, base::Span where) -> bool {
            if (!type.valid() || kind(type) == TypeKind::Error) {
                return true;
            }
            const auto issue = not_detached_reason(
                package_,
                ctx_.interner,
                ctx_.lowerer,
                ctx_.typed,
                types_,
                type
            );
            if (!issue) {
                return true;
            }
            const std::string shown = printer_.show(type);
            if (issue->path.empty()) {
                error(
                    type_error::not_detached,
                    where,
                    std::format("type `{}` is not Detached: {}", shown, issue->reason)
                );
            } else {
                error(
                    type_error::not_detached,
                    where,
                    std::format(
                        "type `{}` is not Detached: {} contains {}",
                        shown,
                        issue->path,
                        issue->reason
                    )
                );
            }
            return false;
        };
        const auto coerce_at = [&](std::size_t index, TypeRef expected) {
            if (index >= args.size()) {
                return TypeRef{};
            }
            const TypeRef actual = check_expr(args[index]);
            static_cast<void>(coerce(actual, expected, span_of(args[index])));
            return actual;
        };
        const auto check_generic_count = [&](std::size_t count) -> bool {
            if (generic_types.size() == count) {
                return true;
            }
            error(
                type_error::generic_arity,
                span,
                std::format(
                    "`{}` takes {} type argument(s), found {}",
                    name,
                    count,
                    generic_types.size()
                )
            );
            return false;
        };

        if (name == "thread_spawn") {
            if (args.size() != 1) {
                check_args_only(args);
                error(type_error::arity, span, "`thread_spawn` takes one entry");
                return primitive(TypeKind::Error);
            }
            if (!check_generic_count(2)) {
                check_args_only(args);
                return primitive(TypeKind::Error);
            }
            const TypeRef entry = generic_at(0);
            const TypeRef result = generic_at(1);
            static_cast<void>(detached(entry, span));
            static_cast<void>(detached(result, span));
            static_cast<void>(coerce_at(0, entry));
            return primitive(TypeKind::Usize);
        }

        if (name == "thread_join") {
            if (args.size() != 1) {
                check_args_only(args);
                error(type_error::arity, span, "`thread_join` takes one handle");
                return primitive(TypeKind::Error);
            }
            if (!check_generic_count(1)) {
                check_args_only(args);
                return primitive(TypeKind::Error);
            }
            const TypeRef result = generic_at(0);
            static_cast<void>(detached(result, span));
            static_cast<void>(coerce_at(0, primitive(TypeKind::Usize)));
            return result;
        }

        if (name == "thread_detach") {
            if (args.size() != 1) {
                check_args_only(args);
                error(type_error::arity, span, "`thread_detach` takes one handle");
                return primitive(TypeKind::Error);
            }
            if (!check_generic_count(0)) {
                check_args_only(args);
                return primitive(TypeKind::Error);
            }
            static_cast<void>(coerce_at(0, primitive(TypeKind::Usize)));
            return primitive(TypeKind::Void);
        }

        if (name == "channel_create") {
            if (args.size() != 4) {
                check_args_only(args);
                error(type_error::arity, span, "`channel_create` takes four arguments");
                return primitive(TypeKind::Error);
            }
            if (!check_generic_count(2)) {
                check_args_only(args);
                return primitive(TypeKind::Error);
            }
            const TypeRef element = generic_at(0);
            const TypeRef allocator = generic_at(1);
            static_cast<void>(detached(element, span));
            const TypeRef buffer = types_.raw(primitive(TypeKind::U8));
            static_cast<void>(coerce_at(0, buffer));
            static_cast<void>(coerce_at(1, primitive(TypeKind::Usize)));
            static_cast<void>(coerce_at(2, allocator));
            const std::array<TypeRef, 4> release_params{
                types_.raw(primitive(TypeKind::Void)),
                buffer,
                primitive(TypeKind::Usize),
                primitive(TypeKind::Usize),
            };
            static_cast<void>(coerce_at(3, types_.fn(release_params, primitive(TypeKind::Void))));
            return primitive(TypeKind::Usize);
        }

        if (name == "channel_send") {
            if (args.size() != 2) {
                check_args_only(args);
                error(type_error::arity, span, "`channel_send` takes two arguments");
                return primitive(TypeKind::Error);
            }
            if (!check_generic_count(1)) {
                check_args_only(args);
                return primitive(TypeKind::Error);
            }
            const TypeRef element = generic_at(0);
            static_cast<void>(detached(element, span));
            static_cast<void>(coerce_at(0, primitive(TypeKind::Usize)));
            static_cast<void>(coerce_at(1, element));
            const std::array<TypeRef, 2> result_args{primitive(TypeKind::Void), element};
            return types_.adt(ctx_.typed.prelude.result, result_args);
        }

        if (name == "channel_recv") {
            if (args.size() != 1) {
                check_args_only(args);
                error(type_error::arity, span, "`channel_recv` takes one handle");
                return primitive(TypeKind::Error);
            }
            if (!check_generic_count(1)) {
                check_args_only(args);
                return primitive(TypeKind::Error);
            }
            const TypeRef element = generic_at(0);
            static_cast<void>(detached(element, span));
            static_cast<void>(coerce_at(0, primitive(TypeKind::Usize)));
            const std::array<TypeRef, 1> option_args{element};
            return types_.adt(ctx_.typed.prelude.option, option_args);
        }

        if (name == "channel_close_sender" || name == "channel_close_receiver" ||
            name == "channel_clone_sender") {
            if (args.size() != 1) {
                check_args_only(args);
                error(type_error::arity, span, std::format("`{}` takes one handle", name));
                return primitive(TypeKind::Error);
            }
            static_cast<void>(coerce_at(0, primitive(TypeKind::Usize)));
            return primitive(TypeKind::Void);
        }
    }

    if (name == "trap_set_handler") {
        if (args.size() != 1) {
            error(type_error::arity, span, "`trap_set_handler` takes one handler");
            return primitive(TypeKind::Void);
        }

        const TypeRef handler = types_.underlying(infer_.resolve(check_expr(args[0])));
        const TypeNode node = types_.node(handler);
        if (node.kind != TypeKind::Fn) {
            error(
                type_error::mismatch,
                span_of(args[0]),
                std::format("the trap handler must be a function, found `{}`", show(handler))
            );
            return primitive(TypeKind::Void);
        }

        const auto params = types_.args(handler);
        const bool shape = params.size() == 4 && params[0] == primitive(TypeKind::StringView) &&
            params[1] == primitive(TypeKind::StringView) &&
            params[2] == primitive(TypeKind::StringView) && params[3] == primitive(TypeKind::U32) &&
            (types_.ret(handler) == primitive(TypeKind::Void) ||
             types_.ret(handler) == primitive(TypeKind::Never));
        if (!shape) {
            error(
                type_error::mismatch,
                span_of(args[0]),
                "the trap handler must be `fn(string_view, string_view, string_view, u32)`"
            );
        }
        return primitive(TypeKind::Void);
    }

    if (name == "assert" && !args.empty()) {
        const TypeRef condition = check_expr(args[0]);
        static_cast<void>(coerce(condition, primitive(TypeKind::Bool), span_of(args[0])));
        check_args_only(args.subspan(1));
        return primitive(TypeKind::Void);
    }

    if (name == "format" || name == "write_fmt") {
        return check_format_intrinsic(name, span, args);
    }

    if (name == "print" && !args.empty()) {
        for (const front::ExprId arg : args) {
            const TypeRef type = check_expr(arg);
            if (!is_printable(types_.kind(types_.underlying(infer_.resolve(type))))) {
                error(
                    type_error::mismatch,
                    span_of(arg),
                    std::format("`print` cannot show a value of type `{}`", show(type))
                );
            }
        }
        return primitive(TypeKind::Void);
    }

    if (name.starts_with("wrapping_") && args.size() == 2) {
        return check_wrapping(args);
    }

    if (name.starts_with("atomic_")) {
        if (args.empty()) {
            error(type_error::arity, span, std::format("`{}` needs a pointer", name));
            return primitive(TypeKind::Error);
        }

        const TypeRef pointer = types_.underlying(infer_.resolve(check_expr(args[0])));
        const TypeNode node = types_.node(pointer);
        if (node.kind != TypeKind::Raw) {
            error(
                type_error::mismatch,
                span_of(args[0]),
                std::format("`{}` needs a `raw<T>` pointer", name)
            );
            return primitive(TypeKind::Error);
        }

        const TypeRef element = TypeRef{node.a};
        const TypeKind element_kind = kind(element);
        const bool scalar = is_integer(element_kind) || element_kind == TypeKind::Bool ||
            element_kind == TypeKind::Char || element_kind == TypeKind::Raw ||
            element_kind == TypeKind::Ref || element_kind == TypeKind::RefMut ||
            element_kind == TypeKind::Param;

        if (!scalar) {
            error(
                type_error::mismatch,
                span_of(args[0]),
                std::format(
                    "atomic operations need a scalar or pointer type, found `{}`",
                    show(element)
                )
            );
            return primitive(TypeKind::Error);
        }

        const auto coerce_arg = [&](std::size_t index) {
            if (index < args.size()) {
                static_cast<void>(coerce(check_expr(args[index]), element, span_of(args[index])));
            }
        };

        if (name == "atomic_load") {
            if (args.size() != 1) {
                error(type_error::arity, span, "`atomic_load` takes one argument");
            }
            return element;
        }

        if (name == "atomic_store") {
            if (args.size() != 2) {
                error(type_error::arity, span, "`atomic_store` takes two arguments");
            }
            coerce_arg(1);
            return primitive(TypeKind::Void);
        }

        if (name == "atomic_swap") {
            if (args.size() != 2) {
                error(type_error::arity, span, "`atomic_swap` takes two arguments");
            }
            coerce_arg(1);
            return element;
        }

        if (name == "atomic_compare_exchange") {
            if (args.size() != 3) {
                error(type_error::arity, span, "`atomic_compare_exchange` takes three arguments");
            }
            coerce_arg(1);
            coerce_arg(2);
            return element;
        }

        if (name.starts_with("atomic_fetch_")) {
            if (!is_integer(element_kind) && element_kind != TypeKind::Param) {
                error(
                    type_error::mismatch,
                    span_of(args[0]),
                    std::format("`{}` needs an integer pointer", name)
                );
            }
            if (args.size() != 2) {
                error(type_error::arity, span, std::format("`{}` takes two arguments", name));
            }
            coerce_arg(1);
            return element;
        }
    }

    check_args_only(args);

    if (name == "unreachable") {
        return primitive(TypeKind::Never);
    }
    if (name == "src_file" || name == "src_func" || name == "target_os" || name == "target_arch" ||
        name == "target_libc" || name == "target_triple") {
        return primitive(TypeKind::StringView);
    }
    if (name == "src_line") {
        return primitive(TypeKind::U32);
    }

    error(type_error::arity, span, std::format("wrong number of arguments for `{}`", name));
    return primitive(TypeKind::Error);
}

TypeRef BodyChecker::check_pointer_memory(
    std::string_view name,
    base::Span span,
    std::span<const front::ExprId> args
) {
    require_unsafe(span, std::format("`{}`", name), false);

    const std::size_t expected = name == "ptr_copy" ? 3 : name == "ptr_write" ? 2 : 1;
    if (args.size() != expected) {
        check_args_only(args);
        error(type_error::arity, span, std::format("`{}` takes {} arguments", name, expected));
        return primitive(TypeKind::Error);
    }

    const TypeRef pointer = types_.underlying(infer_.resolve(check_expr(args[0])));
    const TypeNode node = types_.node(pointer);
    if (node.kind != TypeKind::Raw) {
        check_args_only(args.subspan(1));
        error(
            type_error::mismatch,
            span_of(args[0]),
            std::format("`{}` needs a `raw<T>` pointer, found `{}`", name, show(pointer))
        );
        return primitive(TypeKind::Error);
    }

    const TypeRef element = TypeRef{node.a};
    if (name == "ptr_write") {
        static_cast<void>(coerce(check_expr(args[1]), element, span_of(args[1])));
    }

    if (name == "ptr_copy") {
        static_cast<void>(coerce(check_expr(args[1]), pointer, span_of(args[1])));
        static_cast<void>(
            coerce(check_expr(args[2]), primitive(TypeKind::Usize), span_of(args[2]))
        );
    }

    return name == "ptr_read" ? element : primitive(TypeKind::Void);
}

TypeRef BodyChecker::check_wrapping(std::span<const front::ExprId> args) {
    const TypeRef lhs = check_expr(args[0]);
    const TypeRef rhs = check_expr(args[1]);

    if (!infer_.unify(lhs, rhs)) {
        error(
            type_error::mismatch,
            span_of(args[1]),
            std::format("expected `{}`, found `{}`", show(lhs), show(rhs))
        );
        return lhs;
    }

    const TypeRef resolved = infer_.resolve(lhs);
    const TypeNode node = types_.node(types_.underlying(resolved));
    const bool integral = is_integer(node.kind) ||
        (node.kind == TypeKind::Infer && infer_.kind_of(node.a) == VarKind::Int) ||
        node.kind == TypeKind::Error;

    if (!integral) {
        error(
            type_error::binary_op,
            span_of(args[0]),
            std::format("wrapping arithmetic needs integers, found `{}`", show(resolved))
        );
    }
    return lhs;
}

}
