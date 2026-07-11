#include <format>
#include <span>
#include <variant>

#include "check/body/checker.hpp"
#include "report/report.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

namespace {

constexpr std::size_t max_deref_steps = 8;

bool is_len_receiver(TypeKind kind) {
    return kind == TypeKind::String || kind == TypeKind::StringView ||
        kind == TypeKind::CStringView || kind == TypeKind::ByteView || is_slice(kind) ||
        kind == TypeKind::Array;
}

bool is_printable(TypeKind kind) {
    return is_numeric(kind) || kind == TypeKind::Bool || kind == TypeKind::Char ||
        kind == TypeKind::String || kind == TypeKind::StringView || kind == TypeKind::Error ||
        kind == TypeKind::Param || kind == TypeKind::Infer;
}

}

void BodyChecker::check_args_only(std::span<const front::ExprId> args) {
    for (const front::ExprId arg : args) {
        static_cast<void>(check_expr(arg));
    }
}

TypeRef BodyChecker::check_call(front::ExprId id, const front::CallExpr& expr) {
    const auto args = ast().expr_lists[expr.args];
    const Resolution& callee = res_.of(expr.callee);

    if (callee.kind == ResKind::Builtin) {
        const DefId def{callee.id};
        if (builtin_kind(package_.defs[def]) == BuiltinKind::Function) {
            record(expr.callee, primitive(TypeKind::Error));
            front::List<front::TypeId> generics;
            if (const auto* name = std::get_if<front::NameExpr>(&ast().exprs[expr.callee].data)) {
                generics = name->generics;
            }
            const TypeRef result = check_intrinsic(def, span_of(id), args, generics);
            check_block_unhinted(expr.block);
            return result;
        }
    }

    TypeRef callee_type = check_expr(expr.callee);
    if (kind(callee_type) == TypeKind::Param) {
        const TypeRef bound = fn_bound_of_param(infer_.resolve(callee_type));
        if (bound.valid()) {
            record(expr.callee, bound);
            callee_type = bound;
        }
    }

    const FnSig* sig = sig_of(callee);
    if (sig != nullptr && sig->is_unsafe) {
        require_unsafe(span_of(id), "call to an unsafe function");
    }

    const bool is_def = callee.kind == ResKind::Item || callee.kind == ResKind::Builtin;
    const bool constructor = is_def && variant_of(DefId{callee.id}).valid();
    const std::string_view name = callee.kind == ResKind::Item
        ? text(package_.defs[DefId{callee.id}].name)
        : std::string_view{};

    if (sig != nullptr && !sig->deprecated.empty()) {
        warning(
            type_error::deprecated,
            span_of(id),
            std::format("`{}` is deprecated: {}", name, sig->deprecated)
        );
    }

    return apply_fn(callee_type, span_of(id), args, expr.block, constructor, sig, name);
}

bool BodyChecker::c_vararg_compatible(TypeRef type) {
    const TypeRef resolved = infer_.resolve(type);
    const TypeNode node = types_.node(types_.underlying(resolved));

    if (node.kind == TypeKind::Error || node.kind == TypeKind::Infer ||
        node.kind == TypeKind::Param) {
        return true;
    }
    if (node.kind == TypeKind::Raw || node.kind == TypeKind::Ref || node.kind == TypeKind::RefMut ||
        node.kind == TypeKind::Fn || node.kind == TypeKind::Bool || node.kind == TypeKind::Char ||
        node.kind == TypeKind::CStringView) {
        return true;
    }
    return is_numeric(node.kind);
}

TypeRef BodyChecker::apply_fn(
    TypeRef callee,
    base::Span span,
    std::span<const front::ExprId> args,
    front::ExprId block,
    bool variant_ctor,
    const FnSig* sig,
    std::string_view function_name
) {
    const TypeRef resolved = infer_.resolve(callee);
    const TypeNode node = types_.node(resolved);

    const bool unknown = node.kind == TypeKind::Error ||
        (node.kind == TypeKind::Infer && infer_.kind_of(node.a) == VarKind::General);
    if (unknown) {
        check_args_only(args);
        check_block_unhinted(block);
        return primitive(TypeKind::Error);
    }

    if (node.kind != TypeKind::Fn) {
        error(
            type_error::not_callable,
            span,
            std::format("cannot call a value of type `{}`", show(resolved))
        );
        check_args_only(args);
        check_block_unhinted(block);
        return primitive(TypeKind::Error);
    }

    const std::size_t mark = scratch_.size();
    for (const TypeRef param : types_.args_of(node)) {
        scratch_.push_back(param);
    }

    const std::size_t count = scratch_.size() - mark;
    const TypeRef ret{node.a};

    if (block.valid() && count == 0) {
        error(type_error::arity, span, "this function does not take a block argument");
        check_args_only(args);
        check_block_unhinted(block);
        return ret;
    }

    const bool variadic = sig != nullptr && sig->is_c_variadic;
    const std::size_t explicit_count = block.valid() ? count - 1 : count;

    if (variadic && block.valid()) {
        error(type_error::arity, span, "a C variadic call cannot take a block argument");
        check_args_only(args);
        check_block_unhinted(block);
        scratch_.resize(mark);
        return ret;
    }

    const bool arity = variadic ? args.size() >= explicit_count : args.size() == explicit_count;
    if (!arity) {
        if (variant_ctor && args.empty() && count == 1) {
            static_cast<void>(infer_.unify(scratch_[mark], primitive(TypeKind::Void)));
            scratch_.resize(mark);
            return ret;
        }

        error(
            type_error::arity,
            span,
            variadic ? std::format(
                           "expected at least {} argument(s), found {}",
                           explicit_count,
                           args.size()
                       )
                     : std::format("expected {} argument(s), found {}", explicit_count, args.size())
        );
        check_args_only(args);
        check_block_unhinted(block);
        scratch_.resize(mark);
        return ret;
    }

    for (std::size_t i = 0; i < explicit_count; ++i) {
        const TypeRef actual = check_expr(args[i]);
        static_cast<void>(coerce(actual, scratch_[mark + i], span_of(args[i])));
    }

    if (variadic) {
        for (std::size_t i = explicit_count; i < args.size(); ++i) {
            const TypeRef actual = check_expr(args[i]);
            const TypeRef argument = infer_.resolve(actual);

            if (kind(argument) == TypeKind::Raw) {
                const TypeRef inner = infer_.resolve(types_.inner(argument));
                const TypeNode argument_node = types_.node(inner);
                if (argument_node.kind == TypeKind::Infer &&
                    infer_.kind_of(argument_node.a) == VarKind::General) {
                    static_cast<void>(
                        infer_.unify(types_.inner(argument), primitive(TypeKind::Void))
                    );
                }
            }

            if (!c_vararg_compatible(actual)) {
                error(
                    type_error::mismatch,
                    span_of(args[i]),
                    std::format(
                        "a C variadic argument must be a scalar, pointer or function, found `{}`",
                        show(actual)
                    )
                );
            }
        }

        check_c_format(function_name, args, explicit_count, span);
        check_block_unhinted(block);
        scratch_.resize(mark);
        return ret;
    }

    if (block.valid()) {
        check_block_against(block, scratch_[mark + explicit_count]);
    }

    scratch_.resize(mark);
    return ret;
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

    if (name == "sqrt_f64" && args.size() == 1) {
        const TypeRef value = check_expr(args[0]);
        static_cast<void>(coerce(value, primitive(TypeKind::F64), span_of(args[0])));
        return primitive(TypeKind::F64);
    }

    if (name == "string_view_from_parts" || name == "byte_view_from_parts") {
        return check_view_parts(name, span, args);
    }

    if (name == "c_string_view_from_raw" || name == "c_string_view_as_raw") {
        return check_c_string_raw(name, span, args);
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
    if (name == "src_file" || name == "src_func") {
        return primitive(TypeKind::StringView);
    }
    if (name == "src_line") {
        return primitive(TypeKind::U32);
    }

    error(type_error::arity, span, std::format("wrong number of arguments for `{}`", name));
    return primitive(TypeKind::Error);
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

TypeRef BodyChecker::check_method_call(front::ExprId id, const front::MethodCallExpr& expr) {
    if (res_.of(id).resolved()) {
        return check_path_call(id, expr);
    }

    return check_instance_call(id, expr);
}

TypeRef BodyChecker::check_path_call(front::ExprId id, const front::MethodCallExpr& expr) {
    const Resolution& resolution = res_.of(id);
    const auto args = ast().expr_lists[expr.args];

    const bool is_def = resolution.kind == ResKind::Item || resolution.kind == ResKind::Builtin;
    const bool constructor = is_def && variant_of(DefId{resolution.id}).valid();
    const std::string_view name = resolution.kind == ResKind::Item
        ? text(package_.defs[DefId{resolution.id}].name)
        : std::string_view{};
    const std::string_view member = text(expr.name);
    const base::Span callee_span = constructor
        ? base::Span{expr.name_offset, expr.name_offset + static_cast<std::uint32_t>(member.size())}
        : span_of(id);

    const TypeRef callee = value_of(resolution, callee_span, expr.generics);

    const FnSig* sig = sig_of(resolution);
    if (sig != nullptr && sig->is_unsafe) {
        require_unsafe(span_of(id), "call to an unsafe function");
    }

    if (sig != nullptr && !sig->deprecated.empty()) {
        warning(
            type_error::deprecated,
            span_of(id),
            std::format("`{}` is deprecated: {}", name, sig->deprecated)
        );
    }

    return apply_fn(callee, span_of(id), args, expr.block, constructor, sig, name);
}

TypeRef BodyChecker::check_instance_call(front::ExprId id, const front::MethodCallExpr& expr) {
    const auto args = ast().expr_lists[expr.args];
    const base::Span span = span_of(id);

    const TypeRef receiver = check_expr(expr.receiver);
    const MethodHit hit = find_method(receiver, expr.name, span);

    if (hit.intrinsic) {
        check_args_only(args);
        check_block_unhinted(expr.block);
        if (!args.empty()) {
            error(type_error::arity, span, "`len` takes no arguments");
        }
        return primitive(TypeKind::Usize);
    }

    if (hit.opaque || hit.sig == nullptr) {
        check_args_only(args);
        check_block_unhinted(expr.block);
        return primitive(TypeKind::Error);
    }

    const FnSig& sig = *hit.sig;
    const Def& def = package_.defs[hit.def];

    if (!sig.deprecated.empty()) {
        warning(
            type_error::deprecated,
            span,
            std::format("`{}` is deprecated: {}", text(expr.name), sig.deprecated)
        );
    }

    if (sig.receiver == front::Receiver::None) {
        error(
            type_error::static_call,
            span,
            std::format(
                "`{}` is a static function; call it as `Type.{}(...)`",
                text(expr.name),
                text(expr.name)
            )
        );
    }

    if (!def.is_pub && def.module != package_.unit_modules[unit_]) {
        error(
            type_error::private_member,
            span,
            std::format("method `{}` is private to its module", text(expr.name))
        );
    }

    if (sig.is_unsafe) {
        require_unsafe(span, "call to an unsafe method");
    }

    if (sig.receiver == front::Receiver::RefMut) {
        const TypeKind receiver_kind = kind(receiver);

        if (receiver_kind == TypeKind::Ref) {
            error(
                type_error::mutability,
                span,
                std::format(
                    "cannot call `&mut self` method `{}` through a `&` reference",
                    text(expr.name)
                )
            );
        } else if (receiver_kind != TypeKind::RefMut) {
            require_mutable_place(expr.receiver, span, "call a `&mut self` method on");
        }
    }

    if (sig.receiver == front::Receiver::RefMut) {
        note_mutation(expr.receiver);
    }

    out_.methods[id.value] = hit.def;

    const TypeRef fn_type = instantiate(sig, expr.generics, span, hit.receiver);
    return apply_fn(fn_type, span, args, expr.block, false, nullptr, {});
}

MethodHit BodyChecker::find_method(TypeRef receiver, base::Symbol name, base::Span span) {
    TypeRef current = infer_.resolve(receiver);

    for (std::size_t step = 0; step < max_deref_steps; ++step) {
        const TypeNode node = types_.node(current);

        if (node.kind == TypeKind::Error || node.kind == TypeKind::SelfParam) {
            return MethodHit::opaque_hit();
        }

        if (node.kind == TypeKind::Infer) {
            const VarKind var = infer_.kind_of(node.a);
            if (var == VarKind::General) {
                error(type_error::infer, span, "the receiver type must be known here");
                return MethodHit::opaque_hit();
            }

            const TypeRef fallback = primitive(var == VarKind::Int ? TypeKind::I32 : TypeKind::F64);
            const MethodHit hit = find_method(fallback, name, span);
            if (hit.sig != nullptr) {
                static_cast<void>(infer_.unify(current, fallback));
            }
            return hit;
        }

        if (is_reference(node.kind)) {
            current = infer_.resolve(TypeRef{node.a});
            continue;
        }

        if (node.kind == TypeKind::Param) {
            return find_bound_method(current, name, span);
        }

        const DefId head =
            node.kind == TypeKind::Adt ? DefId{node.a} : ctx_.typed.prelude.def_of(node.kind);

        const DefId member = head.valid() ? package_.members.find(head, name) : DefId{};
        if (member.valid() && package_.defs[member].kind == DefKind::Method) {
            const FnSig* sig = ctx_.typed.sigs.fn(member);
            if (sig != nullptr) {
                return MethodHit::found(member, sig, current);
            }
        }

        const bool viewable = node.kind == TypeKind::SliceMut || node.kind == TypeKind::Array;
        const DefId view =
            viewable ? package_.members.find(ctx_.typed.prelude.slice, name) : DefId{};
        const FnSig* view_sig = view.valid() ? ctx_.typed.sigs.fn(view) : nullptr;
        if (view_sig != nullptr && package_.defs[view].kind == DefKind::Method) {
            return MethodHit::found(view, view_sig, types_.slice(TypeRef{node.a}, false));
        }

        if (text(name) == "len" && is_len_receiver(node.kind)) {
            return MethodHit::intrinsic_hit();
        }

        const bool concrete = node.kind != TypeKind::Param && node.kind != TypeKind::SelfParam &&
            node.kind != TypeKind::Closure && node.kind != TypeKind::Fn;
        if (!concrete) {
            return MethodHit::opaque_hit();
        }

        std::vector<base::Symbol> candidates;
        if (head.valid()) {
            package_.members.names_of(head, candidates);
        }
        error(
            type_error::unknown_method,
            span,
            with_suggestion(
                std::format("no method `{}` found for type `{}`", text(name), show(current)),
                closest_name(text(name), candidates, ctx_.interner),
                ctx_.interner
            )
        );
        return MethodHit::opaque_hit();
    }

    return MethodHit::opaque_hit();
}

DefId BodyChecker::find_interface_method(
    DefId interface,
    base::Symbol name,
    std::size_t depth
) const {
    if (depth >= max_deref_steps || !interface.valid()) {
        return DefId{};
    }

    const DefId member = package_.members.find(interface, name);
    if (member.valid()) {
        return member;
    }

    const Def& def = package_.defs[interface];
    if (def.kind != DefKind::Interface) {
        return DefId{};
    }

    const front::Ast& owner = package_.ast(def.unit);
    const auto& decl = std::get<front::InterfaceItem>(owner.items[def.item].data);

    for (const front::TypeId bound : owner.type_lists[decl.bounds]) {
        const DefId parent = ctx_.lowerer.bound_def(def.unit, bound);
        const DefId found = find_interface_method(parent, name, depth + 1);
        if (found.valid()) {
            return found;
        }
    }

    return DefId{};
}

MethodHit BodyChecker::find_bound_method(TypeRef param, base::Symbol name, base::Span span) {
    const TypeNode node = types_.node(param);
    if (node.b == builtin_unit) {
        return MethodHit::opaque_hit();
    }

    const front::Ast& owner = package_.ast(node.b);
    const front::List<front::GenericParam> one{.start = node.a, .count = 1};
    const front::GenericParam& generic = owner.generic_params[one][0];

    bool opaque = false;
    for (const front::TypeId bound : owner.type_lists[generic.bounds]) {
        const DefId interface = ctx_.lowerer.bound_def(node.b, bound);
        if (!interface.valid()) {
            continue;
        }

        const DefId declared = package_.members.find(interface, name);
        if (declared.valid()) {
            const FnSig* sig = ctx_.typed.sigs.fn(declared);
            if (sig != nullptr) {
                return MethodHit::found(declared, sig, param);
            }
        }

        if (ctx_.typed.prelude.interface_of(interface) != InterfaceClass::None) {
            opaque = true;
            continue;
        }

        const DefId member = find_interface_method(interface, name, 0);
        const FnSig* sig = member.valid() ? ctx_.typed.sigs.fn(member) : nullptr;
        if (sig != nullptr) {
            return MethodHit::found(member, sig, param);
        }
    }

    if (!opaque) {
        error(
            type_error::unknown_method,
            span,
            std::format(
                "no method `{}` found for type parameter `{}`; add a bound that declares it",
                text(name),
                show(param)
            )
        );
    }

    return MethodHit::opaque_hit();
}

}
