#include <format>
#include <variant>

#include "check/body/checker.hpp"
#include "types/core/errors.hpp"
#include "types/lower/subst.hpp"

namespace mosaic::sema {

TypeRef BodyChecker::check_for(front::ExprId id, const front::ForExpr& expr) {
    TypeRef element = primitive(TypeKind::Error);

    if (expr.iterable.valid()) {
        const TypeRef iterable = check_expr(expr.iterable);
        const auto* range = std::get_if<front::RangeExpr>(&ast().exprs[expr.iterable].data);

        if (range != nullptr) {
            element = range_element(*range, span_of(expr.iterable));
        } else {
            element = iteration_element(id, iterable, span_of(expr.iterable));
        }
    }

    check_pattern(expr.pattern, element);

    loops_.push_back(
        LoopFrame{.label = expr.label, .is_loop = false, .has_break = false, .break_type = {}}
    );
    if (expr.body.valid()) {
        static_cast<void>(check_expr(expr.body));
    }
    loops_.pop_back();

    return primitive(TypeKind::Void);
}

TypeRef BodyChecker::range_element(const front::RangeExpr& range, base::Span span) {
    TypeRef element = primitive(TypeKind::Error);

    const front::ExprId bound = range.lower.valid() ? range.lower : range.upper;
    element = bound.valid() ? out_.exprs[bound.value] : element;

    const TypeNode node = types_.node(infer_.resolve(element));
    const bool integral = is_integer(node.kind) || node.kind == TypeKind::Error ||
        (node.kind == TypeKind::Infer && infer_.kind_of(node.a) == VarKind::Int);
    if (!integral) {
        error(
            type_error::mismatch,
            span,
            std::format("range bounds must be integers, found `{}`", show(element))
        );
    }
    return element;
}

TypeRef BodyChecker::iteration_element(front::ExprId loop, TypeRef iterable, base::Span span) {
    const TypeRef resolved = infer_.resolve(iterable);
    const TypeKind resolved_kind = types_.kind(resolved);
    if (resolved_kind == TypeKind::Error || resolved_kind == TypeKind::Infer) {
        return primitive(TypeKind::Error);
    }

    const TypeRef peeled = peel_references(resolved);
    const TypeKind peeled_kind = types_.kind(peeled);
    if (peeled_kind == TypeKind::Array || is_slice(peeled_kind)) {
        return types_.element(peeled);
    }

    if (is_reference(resolved_kind)) {
        return viewed_element(loop, resolved, span);
    }
    return protocol_element(loop, resolved, span);
}

TypeRef BodyChecker::viewed_element(front::ExprId loop, TypeRef iterable, base::Span span) {
    const bool is_mut = types_.kind(iterable) == TypeKind::RefMut;
    const TypeRef collection = infer_.resolve(types_.inner(iterable));
    const TypeNode node = types_.node(collection);

    const std::string_view view_name = is_mut ? "as_slice_mut" : "as_slice";
    const auto symbol = ctx_.interner.find(view_name);
    const DefId member = node.kind == TypeKind::Adt && symbol
        ? package_.members.find(DefId{node.a}, *symbol)
        : DefId{};
    const FnSig* sig = member.valid() ? ctx_.typed.sigs.fn(member) : nullptr;

    if (sig == nullptr || package_.defs[member].kind != DefKind::Method) {
        error(
            type_error::not_iterable,
            span,
            std::format(
                "`for` cannot iterate over `{}`; `{}` has no `{}` method to view its elements",
                show(iterable),
                show(collection),
                view_name
            )
        );
        return primitive(TypeKind::Error);
    }

    const TypeRef method_type = instantiate(*sig, {}, span, collection);
    const TypeRef view = infer_.resolve(types_.ret(method_type));
    const TypeKind expected_view = is_mut ? TypeKind::SliceMut : TypeKind::Slice;
    const front::Receiver expected_receiver =
        is_mut ? front::Receiver::RefMut : front::Receiver::Ref;
    if (sig->is_static || sig->is_unsafe || sig->receiver != expected_receiver ||
        !types_.args(method_type).empty() || types_.kind(view) != expected_view) {
        error(
            type_error::not_iterable,
            span,
            std::format(
                "`{}` must take only its receiver and return the matching slice type",
                view_name
            )
        );
        return primitive(TypeKind::Error);
    }
    const TypeRef element = infer_.resolve(types_.element(view));

    out_.methods[loop.value] = member;
    return types_.ref(element, is_mut);
}

TypeRef BodyChecker::protocol_element(front::ExprId loop, TypeRef iterable, base::Span span) {
    const DefId interface = iterator_interface();
    const TypeNode node = types_.node(iterable);

    std::vector<TypeRef> arguments;
    DefId next;
    const auto next_symbol = ctx_.interner.find("next");

    if (node.kind == TypeKind::Adt && interface.valid() && next_symbol) {
        const DefId adt{node.a};
        const AdtInfo* info = ctx_.typed.adts.find(adt);
        if (info != nullptr && ctx_.typed.sigs.conforms(adt, interface)) {
            Substitution subst(types_);
            subst.add(info->unit, info->param_base, types_.args(iterable));
            for (const TypeRef argument : ctx_.typed.sigs.conformance_args(adt, interface)) {
                arguments.push_back(subst.apply(argument));
            }
            next = package_.members.find(adt, *next_symbol);
        }
    } else if (node.kind == TypeKind::Param && interface.valid() && next_symbol) {
        arguments = bound_arguments(iterable, interface);
        next = package_.members.find(interface, *next_symbol);
    }

    if (arguments.size() != 1 || !next.valid()) {
        error(
            type_error::not_iterable,
            span,
            std::format(
                "`for` cannot iterate over `{}`; use a range, a slice, a reference to a "
                "collection with `as_slice`, or a type that conforms to `Iterator`",
                show(iterable)
            )
        );
        return primitive(TypeKind::Error);
    }

    out_.methods[loop.value] = next;
    return arguments[0];
}

DefId BodyChecker::iterator_interface() {
    if (iterator_searched_) {
        return iterator_interface_;
    }

    iterator_searched_ = true;
    for (std::uint32_t i = 0; i < package_.defs.size(); ++i) {
        const Def& def = package_.defs[DefId{i}];
        if (def.kind == DefKind::Interface && text(def.name) == "Iterator" && def.module.valid() &&
            text(package_.modules[def.module].path) == "std.core.iter") {
            iterator_interface_ = DefId{i};
            break;
        }
    }
    return iterator_interface_;
}

}
