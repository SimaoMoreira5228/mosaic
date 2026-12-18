#include <algorithm>
#include <format>
#include <utility>
#include <variant>

#include "check/body/checker.hpp"
#include "types/adt/detached.hpp"
#include "types/adt/linear.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

BodyChecker::BodyChecker(CheckContext& context, std::uint32_t unit) :
    ctx_(context), package_(context.resolved.package), unit_(unit),
    res_(context.resolved.units[unit]), out_(context.typed.units[unit]),
    types_(TypeTable::overlay(context.typed.types)), infer_(types_),
    printer_(types_, package_, context.interner, &infer_),
    permissive_(package_.modules[package_.unit_modules[unit]].permissive) {
}

void BodyChecker::error(std::string_view code, base::Span span, std::string message) {
    ctx_.diagnostics.error(code, package_.units[unit_].file, span, std::move(message));
}

void BodyChecker::warning(std::string_view code, base::Span span, std::string message) {
    ctx_.diagnostics.warning(code, package_.units[unit_].file, span, std::move(message));
}

void BodyChecker::note(std::string_view code, base::Span span, std::string message) {
    ctx_.diagnostics.note(code, package_.units[unit_].file, span, std::move(message));
}

void BodyChecker::begin_body(front::ItemId item) {
    range_ = res_.bodies[item.value];
    locals_.assign(range_.count, TypeRef{});
    errors_before_ = ctx_.diagnostics.error_count();
    closure_base_ = ctx_.typed.closures.size();
}

void BodyChecker::check_fn(front::ItemId item, const FnSig& sig) {
    const auto& fn = std::get<front::FnItem>(ast().items[item].data);
    if (!fn.body.valid()) {
        return;
    }

    begin_body(item);
    self_ = sig.self_type;
    receiver_ = fn.receiver;
    ret_ = ctx_.typed.types.ret(sig.type);
    unsafe_depth_ = sig.is_unsafe ? 1 : 0;

    bind_params(sig, fn);
    check_body_type(fn.body, ret_);
    finish_body();
}

void BodyChecker::check_const(front::ItemId item, DefId def) {
    const auto& decl = std::get<front::ConstItem>(ast().items[item].data);
    if (!decl.value.valid()) {
        return;
    }

    begin_body(item);
    const TypeRef declared = ctx_.typed.sigs.value(def);
    ret_ = declared.valid() ? declared : primitive(TypeKind::Error);

    const TypeRef actual = check_expr(decl.value);
    static_cast<void>(coerce(actual, ret_, span_of(decl.value)));
    finish_body();
}

void BodyChecker::check_test(front::ItemId item) {
    const auto& decl = std::get<front::TestItem>(ast().items[item].data);
    if (!decl.body.valid()) {
        return;
    }

    begin_body(item);
    ret_ = primitive(TypeKind::Void);
    static_cast<void>(check_expr(decl.body));
    finish_body();
}

void BodyChecker::bind_params(const FnSig& sig, const front::FnItem& fn) {
    std::size_t index = 0;

    if (fn.receiver != front::Receiver::None) {
        const TypeRef self = self_.valid() ? self_ : primitive(TypeKind::Error);
        TypeRef type = self;
        if (fn.receiver != front::Receiver::Value) {
            type = types_.ref(self, fn.receiver == front::Receiver::RefMut);
        }

        locals_[index++] = type;
    }

    const auto params = ctx_.typed.types.args(sig.type);
    for (const TypeRef param : params) {
        if (index < locals_.size()) {
            locals_[index++] = param;
        }
    }
}

void BodyChecker::check_body_type(front::ExprId body, TypeRef expected) {
    const TypeRef actual = check_expr(body);

    const auto* block = std::get_if<front::BlockExpr>(&ast().exprs[body].data);
    const bool has_tail = block != nullptr && block->tail.valid();
    const base::Span where = has_tail ? span_of(block->tail) : span_of(body);

    static_cast<void>(coerce(actual, expected, where));
}

void BodyChecker::finish_body() {
    Finalizer finalizer(ctx_.typed.types, types_, infer_);

    report_uninferred();
    report_literals(finalizer);
    finish_closures(finalizer);
    report_bounds(finalizer);

    for (const front::ExprId id : touched_exprs_) {
        out_.exprs[id.value] = finalizer.finalize(out_.exprs[id.value]);
    }
    for (const front::PatternId id : touched_patterns_) {
        out_.patterns[id.value] = finalizer.finalize(out_.patterns[id.value]);
    }
    for (std::size_t i = 0; i < locals_.size(); ++i) {
        out_.locals[range_.start + i] = finalizer.finalize(locals_[i]);
    }
}

void BodyChecker::report_uninferred() {
    if (ctx_.diagnostics.error_count() != errors_before_) {
        return;
    }

    for (std::size_t i = 0; i < locals_.size(); ++i) {
        const LocalDef& local = res_.locals[range_.start + i];
        if (local.kind != LocalKind::Binding || !locals_[i].valid()) {
            continue;
        }

        if (!has_unresolved(locals_[i], 0)) {
            continue;
        }

        error(
            type_error::infer,
            local.span,
            std::format("cannot infer the type of `{}`; add a type annotation", text(local.name))
        );
    }
}

bool BodyChecker::has_unresolved(TypeRef type, std::size_t depth) {
    if (depth >= max_type_depth) {
        return false;
    }

    const TypeRef resolved = infer_.resolve(type);
    const TypeNode node = types_.node(resolved);

    switch (node.kind) {
    case TypeKind::Infer:
        return infer_.kind_of(node.a) == VarKind::General;
    case TypeKind::Ref:
    case TypeKind::RefMut:
    case TypeKind::Raw:
    case TypeKind::Slice:
    case TypeKind::SliceMut:
    case TypeKind::Array:
        return has_unresolved(TypeRef{node.a}, depth + 1);
    case TypeKind::Adt: {
        for (std::size_t i = 0; i < node.c; ++i) {
            if (has_unresolved(types_.args_of(node)[i], depth + 1)) {
                return true;
            }
        }
        return false;
    }
    default:
        return false;
    }
}

void BodyChecker::report_literals(Finalizer& finalizer) {
    for (const LiteralCheck& literal : literals_) {
        const TypeRef type = finalizer.finalize(literal.type);
        const TypeKind kind = ctx_.typed.types.kind(type);
        if (!is_integer(kind)) {
            continue;
        }

        const std::string name = type_name(ctx_.typed, package_, ctx_.interner, type);
        const unsigned bits = integer_bits(kind);

        if (!is_signed(kind) && literal.negated) {
            if (literal.value != 0) {
                error(
                    type_error::unary_op,
                    literal.span,
                    std::format("cannot negate unsigned type `{}`", name)
                );
            }
            continue;
        }

        std::uint64_t limit = ~std::uint64_t{0};
        if (is_signed(kind)) {
            limit = (std::uint64_t{1} << (bits - 1)) - 1;
            limit += literal.negated ? 1U : 0U;
        } else if (bits < 64) {
            limit = (std::uint64_t{1} << bits) - 1;
        }

        if (literal.value > limit) {
            error(
                type_error::literal_range,
                literal.span,
                std::format(
                    "literal `{}{}` does not fit in `{}`",
                    literal.negated ? "-" : "",
                    literal.value,
                    name
                )
            );
        }
    }
}

void BodyChecker::report_bounds(Finalizer& finalizer) {
    for (const BoundCheck& bound : bounds_) {
        if (bound.arena_allocator.valid()) {
            report_arena(bound, finalizer);
            continue;
        }

        const TypeRef type = finalizer.finalize(bound.type);
        if (bound.affine) {
            if (is_linear_type(ctx_.typed, ctx_.typed.types, type)) {
                error(
                    type_error::linear,
                    bound.span,
                    std::format(
                        "type parameters are affine, so they cannot be instantiated with the "
                        "linear type `{}`",
                        type_name(ctx_.typed, package_, ctx_.interner, type)
                    )
                );
            }
            continue;
        }

        if (ctx_.typed.prelude.interface_of(bound.interface) == InterfaceClass::Detached) {
            const auto issue = not_detached_reason(
                package_,
                ctx_.interner,
                ctx_.lowerer,
                ctx_.typed,
                ctx_.typed.types,
                type
            );
            if (!issue) {
                continue;
            }
            const std::string shown = type_name(ctx_.typed, package_, ctx_.interner, type);
            if (issue->path.empty()) {
                error(
                    type_error::not_detached,
                    bound.span,
                    std::format("type `{}` is not Detached: {}", shown, issue->reason)
                );
            } else {
                error(
                    type_error::not_detached,
                    bound.span,
                    std::format(
                        "type `{}` is not Detached: {} contains {}",
                        shown,
                        issue->path,
                        issue->reason
                    )
                );
            }
            continue;
        }

        if (satisfies(ctx_.typed.types, type, bound.interface, 0)) {
            continue;
        }

        error(
            type_error::bound,
            bound.span,
            std::format(
                "type `{}` does not implement `{}`",
                type_name(ctx_.typed, package_, ctx_.interner, type),
                text(package_.defs[bound.interface].name)
            )
        );
    }
}

}
