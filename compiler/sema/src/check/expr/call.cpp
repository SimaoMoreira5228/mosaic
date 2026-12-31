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
        is_fn_signature(node.kind) || node.kind == TypeKind::Bool || node.kind == TypeKind::Char ||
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

    if (!is_fn_signature(node.kind)) {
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

    std::size_t min_count = explicit_count;
    if (!variadic && sig != nullptr && sig->item.valid()) {
        const front::Ast& owner = package_.ast(sig->unit);
        const auto* fn = std::get_if<front::FnItem>(&owner.items[sig->item].data);
        if (fn != nullptr) {
            const auto params = owner.params[fn->params];
            for (std::size_t i = 0; i < explicit_count && i < params.size(); ++i) {
                if (params[i].default_value.valid()) {
                    min_count = i;
                    break;
                }
            }
        }
    }

    const bool arity = variadic ? args.size() >= explicit_count
                                : args.size() >= min_count && args.size() <= explicit_count;
    if (!arity) {
        if (variant_ctor && args.empty() && count == 1) {
            static_cast<void>(infer_.unify(scratch_[mark], primitive(TypeKind::Void)));
            scratch_.resize(mark);
            return ret;
        }

        const std::string message = variadic
            ? std::format("expected at least {} argument(s), found {}", explicit_count, args.size())
            : min_count == explicit_count
            ? std::format("expected {} argument(s), found {}", explicit_count, args.size())
            : std::format(
                  "expected between {} and {} argument(s), found {}",
                  min_count,
                  explicit_count,
                  args.size()
              );
        error(type_error::arity, span, message);
        check_args_only(args);
        check_block_unhinted(block);
        scratch_.resize(mark);
        return ret;
    }

    const std::size_t checked = variadic ? explicit_count : args.size();
    for (std::size_t i = 0; i < checked; ++i) {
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

TypeRef BodyChecker::check_method_call(front::ExprId id, const front::MethodCallExpr& expr) {
    if (res_.of(id).resolved()) {
        return check_path_call(id, expr);
    }

    if (res_.of(expr.receiver).kind == ResKind::GenericParam) {
        return check_type_param_call(id, expr);
    }

    return check_instance_call(id, expr);
}

TypeRef BodyChecker::check_type_param_call(front::ExprId id, const front::MethodCallExpr& expr) {
    const auto args = ast().expr_lists[expr.args];
    const base::Span span = span_of(id);
    const TypeRef param = types_.param(unit_, res_.of(expr.receiver).id);
    record(expr.receiver, param);

    const MethodHit hit = find_bound_method(param, expr.name, span);
    if (hit.opaque || hit.sig == nullptr) {
        check_args_only(args);
        check_block_unhinted(expr.block);
        return primitive(TypeKind::Error);
    }

    const FnSig& sig = *hit.sig;
    const Def& def = package_.defs[hit.def];
    if (!sig.is_static) {
        error(
            type_error::static_call,
            span,
            std::format(
                "`{}` is an instance method; call it on a value of type `{}`",
                text(expr.name),
                show(param)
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

    out_.methods[id.value] = hit.def;
    const TypeRef fn_type = instantiate(sig, expr.generics, span, param);
    return apply_fn(fn_type, span, args, expr.block, false, &sig, {});
}

TypeRef BodyChecker::check_path_call(front::ExprId id, const front::MethodCallExpr& expr) {
    const Resolution& resolution = res_.of(id);
    const auto args = ast().expr_lists[expr.args];

    const bool is_def = resolution.kind == ResKind::Item || resolution.kind == ResKind::Builtin;
    if (resolution.kind == ResKind::Builtin &&
        builtin_kind(package_.defs[DefId{resolution.id}]) == BuiltinKind::Function) {
        const TypeRef result =
            check_intrinsic(DefId{resolution.id}, span_of(id), args, expr.generics);
        check_block_unhinted(expr.block);
        return result;
    }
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
    return apply_fn(fn_type, span, args, expr.block, false, &sig, {});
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
            node.kind != TypeKind::Closure && !is_fn_signature(node.kind);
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
