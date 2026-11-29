#include <algorithm>
#include <utility>
#include <variant>

#include "lower/lowerer.hpp"

namespace mosaic::mir {

bool FunctionLowerer::block_lowerable(front::ExprId block) const {
    return block.valid() && kind(type_of(block)) == sema::TypeKind::Closure;
}

LocalId FunctionLowerer::captured_root(std::uint32_t id) {
    const auto captures = typed_.closures.captures_of(*closure_);
    const auto found = std::ranges::find(captures, id, &sema::Capture::local);
    if (found == captures.end()) {
        report_unsupported({}, "a variable captured by this block");
        return LocalId{env_local};
    }

    const auto index = static_cast<std::uint32_t>(found - captures.begin());
    if (!capture_locals_.empty()) {
        return capture_locals_[index];
    }

    const sema::TypeRef env_type = body_.types.closure(closure_id_);
    proj_.push_back(Projection{.kind = ProjectionKind::Deref, .type = env_type});

    const sema::TypeRef held =
        closure_->is_move ? found->type : body_.types.ref(found->type, found->mutated);
    proj_.push_back(Projection{.kind = ProjectionKind::Field, .value = index, .type = held});

    if (!closure_->is_move) {
        proj_.push_back(Projection{.kind = ProjectionKind::Deref, .type = found->type});
    }
    return LocalId{env_local};
}

Operand FunctionLowerer::lower_block_operand(front::ExprId block) {
    const sema::TypeRef type = type_of(block);
    const sema::ClosureInfo& info = typed_.closures.info(body_.types.node(type).a);
    const base::Span span = span_of(block);

    const std::size_t mark = operands_.size();
    for (const sema::Capture& capture : typed_.closures.captures_of(info)) {
        const std::size_t chain = proj_.size();
        const LocalId root = root_of_local(capture.local);
        const Place source = finish_place(root, chain);

        if (info.is_move) {
            operands_.push_back(operand_of(source, capture.type));
            continue;
        }

        const sema::TypeRef ref_type = body_.types.ref(capture.type, capture.mutated);
        const LocalId held = new_temp(ref_type);
        builder_.emit(
            span,
            Assign{
                .dest = builder_.place(held),
                .value = Borrow{
                    .kind = capture.mutated ? BorrowKind::Mut : BorrowKind::Shared,
                    .place = source,
                },
            }
        );
        operands_.push_back(operand_of(builder_.place(held), ref_type));
    }

    const List<Operand> list = builder_.add_operands(
        std::span<const Operand>(operands_).subspan(mark, operands_.size() - mark)
    );
    operands_.resize(mark);

    const LocalId env = new_temp(type);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(env),
            .value = Aggregate{.kind = AggregateKind::Closure, .type = type, .operands = list},
        }
    );

    pending_.push_back(
        PendingClosure{
            .id = body_.types.node(type).a,
            .item = owner_item_,
            .name = body_.name,
        }
    );
    return operand_of(builder_.place(env), type);
}

void FunctionLowerer::lower_closure(const PendingClosure& pending) {
    const sema::ClosureInfo& info = typed_.closures.info(pending.id);
    const auto& closure = std::get<front::ClosureExpr>(ast_.exprs[info.expr].data);

    closure_ = &info;
    closure_id_ = pending.id;
    capture_locals_.clear();
    owner_item_ = pending.item;
    range_ = res_.bodies[pending.item.value];
    ret_type_ = typed_.types.ret(info.sig);
    outer_return_type_ = info.outer_return.valid() ? info.outer_return : ret_type_;

    body_.kind = BodyKind::Closure;
    body_.item = pending.item;
    body_.unit = unit_;
    body_.name = pending.name;
    body_.closure = pending.id;

    static_cast<void>(builder_.new_local(LocalDecl{.type = ret_type_, .kind = LocalKind::Return}));

    const sema::TypeRef closure_type = body_.types.closure(pending.id);
    const sema::TypeRef env_type =
        info.consumes_captures() ? closure_type : body_.types.ref(closure_type, true);
    static_cast<void>(builder_.new_local(LocalDecl{.type = env_type, .kind = LocalKind::Arg}));

    const auto names = ast_.symbol_lists[closure.params];
    const auto sig_params = typed_.types.args(info.sig).size();
    const std::size_t declared =
        names.empty() ? std::min<std::size_t>(sig_params, 1) : names.size();
    body_.arg_count = 1 + static_cast<std::uint32_t>(declared);

    for (std::uint32_t id = info.first_local; id < info.end_local; ++id) {
        const sema::LocalDef& def = res_.locals[range_.start + id];
        const bool is_arg = id - info.first_local < declared;

        static_cast<void>(builder_.new_local(
            LocalDecl{
                .type = facts_.locals[range_.start + id],
                .kind = is_arg ? LocalKind::Arg : LocalKind::Var,
                .name = def.name,
                .is_mut = def.is_mut,
                .has_name = true,
            }
        ));
    }

    const base::Span span = ast_.exprs[info.expr].span;
    if (info.consumes_captures()) {
        const auto captures = typed_.closures.captures_of(info);
        for (std::uint32_t i = 0; i < captures.size(); ++i) {
            const sema::Capture& capture = captures[i];
            const std::uint32_t outer = range_.start + capture.local;
            const bool is_mut = outer < res_.locals.size() && res_.locals[outer].is_mut;
            const LocalId local = builder_.new_local(
                LocalDecl{
                    .type = capture.type,
                    .kind = LocalKind::Var,
                    .name = capture.name,
                    .is_mut = is_mut,
                    .has_name = true,
                }
            );
            capture_locals_.push_back(local);

            const Projection field{
                .kind = ProjectionKind::Field,
                .value = i,
                .type = capture.type,
            };
            const Place source =
                builder_.place(LocalId{env_local}, std::span<const Projection>(&field, 1));
            builder_.emit(
                span,
                Assign{
                    .dest = builder_.place(local),
                    .value = Use{.operand = operand_of(source, capture.type)},
                }
            );
            if (copy_.needs_release(capture.type)) {
                register_drop(local, span);
            }
        }

        builder_.emit(span, MarkConsumed{.place = builder_.place(LocalId{env_local})});
    }

    for (std::uint32_t i = 2; i <= body_.arg_count; ++i) {
        if (copy_.needs_release(body_.locals[i].type)) {
            register_drop(LocalId{i}, span);
        }
    }

    lower_root(closure.body, true);
    finish();
}

std::vector<PendingClosure> FunctionLowerer::take_pending() {
    return std::move(pending_);
}

}
