#include "lower/lowerer.hpp"

namespace mosaic::mir {

// TODO: guarded arms bind before the guard; the ownership pass must not treat that as a move.
void FunctionLowerer::lower_match_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::MatchExpr& expr
) {
    const base::Span span = span_of(id);
    sema::TypeRef type;
    const Place scrutinee = lower_scrutinee(expr.scrutinee, type);

    const BlockId join = builder_.new_block();
    const auto arms = ast_.match_arms[expr.arms];

    for (std::size_t i = 0; i < arms.size(); ++i) {
        const front::MatchArm& arm = arms[i];
        const bool last = i + 1 == arms.size();
        const BlockId next = last ? builder_.unreachable_block() : builder_.new_block();
        const std::size_t mark = cleanup_.size();

        choices_.clear();
        test_pattern(arm.pattern, scrutinee, type, next);
        bind_pattern(arm.pattern, scrutinee, type);

        if (arm.guard.valid()) {
            const BlockId body = builder_.new_block();
            lower_branch(arm.guard, body, next);
            static_cast<void>(builder_.enter(body));
        }

        register_pattern_drops(arm.pattern, 0);
        lower_into(dest, dest_type, arm.body);
        pop_scope(mark);
        builder_.terminate(arm.span, Goto{.target = join});

        if (!last) {
            static_cast<void>(builder_.enter(next));
        }
    }

    if (arms.empty()) {
        builder_.terminate(span, Unreachable{});
    }
    static_cast<void>(builder_.enter(join));
}

}
