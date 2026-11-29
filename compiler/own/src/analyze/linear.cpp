#include "types/adt/linear.hpp"
#include "analyze/analyzer.hpp"

namespace mosaic::own {

bool Analyzer::is_linear(sema::TypeRef type) const {
    return sema::is_linear_type(env_.typed, body_->types, type);
}

void Analyzer::transfer_require(const mir::RequireConsumed& require) {
    const Resolved resolved = resolve(require.place);
    if (resolved.indirect) {
        if (report_ && require.overwrite) {
            error(
                code::unconsumed,
                span_,
                "linear value " + describe(require.place) +
                    " is behind a reference, so overwriting it would lose the old value; "
                    "consume it first or replace the whole owner"
            );
        }
        return;
    }

    if (!facts_.paths[resolved.path].tracked) {
        return;
    }

    const std::uint8_t states = state_.paths[resolved.path];
    const bool available = (states & place_state::available) != 0;

    if (report_ && available) {
        if (require.overwrite || !subtree_has_moved_descendant(resolved.path)) {
            report_unconsumed(require, resolved.path, states);
        } else {
            report_partial_consume(require, resolved.path);
        }
    }

    set_subtree(resolved.path, place_state::consumed);
}

void Analyzer::transfer_mark(const mir::MarkConsumed& mark) {
    const Resolved resolved = resolve(mark.place);
    if (!resolved.indirect) {
        set_subtree(resolved.path, place_state::consumed);
    }
}

bool Analyzer::subtree_has_moved_descendant(std::uint32_t path) const {
    for (std::uint32_t i = path + 1; i < facts_.paths[path].end; ++i) {
        if (facts_.paths[i].tracked && (state_.paths[i] & place_state::moved) != 0) {
            return true;
        }
    }
    return false;
}

void Analyzer::report_unconsumed(
    const mir::RequireConsumed& require,
    std::uint32_t path,
    std::uint8_t states
) {
    const bool anonymous =
        !body_->local(require.place.local).has_name && require.place.projections.empty();
    const std::string name = anonymous ? "a temporary value" : describe(require.place);
    const bool everywhere = states == place_state::available;

    if (require.overwrite) {
        error(
            everywhere ? code::unconsumed : code::consume_join,
            span_,
            name +
                " is linear and may still be available when it is overwritten; consume it before " +
                "assigning a new value"
        );
        return;
    }

    if (everywhere) {
        error(
            code::unconsumed,
            span_,
            name +
                " is linear and is never consumed on this path; pass it to a function, destructure "
                "it or return it"
        );
    } else {
        error(
            code::consume_join,
            span_,
            name + " is linear and is consumed on some paths but not on others"
        );
        if ((states & place_state::moved) != 0) {
            explain_moved(path);
        }
    }

    if (!require.exit.empty()) {
        note(require.exit, "it is still available when the scope exits here");
    }
}

void Analyzer::report_partial_consume(const mir::RequireConsumed& require, std::uint32_t path) {
    for (std::uint32_t i = path + 1; i < facts_.paths[path].end; ++i) {
        if (!facts_.paths[i].tracked || (state_.paths[i] & place_state::moved) == 0 ||
            flagged_moves_[i] != 0) {
            continue;
        }

        error(
            code::move_partial,
            span_,
            describe_path(i) + " was moved out of " + describe(require.place) +
                ", so the rest of it cannot be consumed; move the whole value or destructure "
                "every field"
        );
        explain_moved(i);
        return;
    }
}

}
