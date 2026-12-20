#include "analyze/analyzer.hpp"
#include "analyze/bits.hpp"

namespace mosaic::own {

namespace {

constexpr std::size_t max_glue_depth = 8;

}

bool Analyzer::prohibits_partial_move(sema::TypeRef type) const {
    return is_linear(type) || certainly_drops(type, 0);
}

bool Analyzer::certainly_drops(sema::TypeRef type, std::size_t depth) const {
    if (depth >= max_glue_depth || is_linear(type)) {
        return false;
    }

    const sema::TypeTable& types = body_->types;

    if (types.kind(type) == sema::TypeKind::Array) {
        return certainly_drops(types.element(type), depth + 1);
    }

    if (types.kind(type) != sema::TypeKind::Adt) {
        return false;
    }

    if (has_drop(type)) {
        return true;
    }

    const sema::DefId def = types.adt_def(type);
    if (env_.typed.prelude.is_structural_wrapper(def)) {
        for (const sema::TypeRef arg : types.args(type)) {
            if (certainly_drops(arg, depth + 1)) {
                return true;
            }
        }
        return false;
    }

    const sema::AdtInfo* info = env_.typed.adts.find(def);
    if (info == nullptr || info->is_union || info->param_count != 0) {
        return false;
    }

    if (!info->is_enum) {
        for (const sema::Payload& field : env_.typed.adts.fields(*info)) {
            if (certainly_drops(field.type, depth + 1)) {
                return true;
            }
        }
        return false;
    }

    for (const sema::VariantInfo& variant : env_.typed.adts.variants_of(*info)) {
        for (const sema::Payload& payload : env_.typed.adts.payload(variant)) {
            if (certainly_drops(payload.type, depth + 1)) {
                return true;
            }
        }
    }
    return false;
}

bool Analyzer::under_user_drop(std::uint32_t path, std::uint32_t root) const {
    for (std::uint32_t parent = facts_.paths[path].parent; parent != none;
         parent = facts_.paths[parent].parent) {
        const PathNode& node = facts_.paths[parent];
        if (node.kind != mir::ProjectionKind::Downcast && has_drop(node.type)) {
            return true;
        }
        if (parent == root) {
            return false;
        }
    }
    return false;
}

void Analyzer::check_drop_complete(
    const Resolved& resolved,
    const mir::DropIfAvailable& drop,
    DropMode mode
) {
    if (!drop.place.projections.empty()) {
        if (mode != DropMode::Always) {
            error(
                code::move_partial,
                span_,
                describe(drop.place) +
                    " may already have been moved out, so assigning to it cannot drop the old "
                    "value; assign the whole value instead"
            );
        }
        return;
    }

    if (!drop.run_glue || (state_.paths[resolved.path] & place_state::available) == 0 ||
        (state_.paths[resolved.path] & place_state::moved) != 0) {
        return;
    }

    for (std::uint32_t i = resolved.path + 1; i < facts_.paths[resolved.path].end; ++i) {
        if (!facts_.paths[i].tracked || (state_.paths[i] & place_state::moved) == 0 ||
            flagged_moves_[i] != 0 || under_user_drop(i, resolved.path)) {
            continue;
        }

        error(
            code::move_partial,
            span_,
            describe_path(i) + " was moved out of " + describe(drop.place) +
                ", so the rest of it cannot be dropped; move the whole value or destructure every "
                "field"
        );
        explain_moved(i);
        return;
    }
}

void Analyzer::check_leaks() {
    for (std::uint32_t local = 1; local < body_->locals.size(); ++local) {
        const mir::LocalDecl& decl = body_->locals[local];
        const std::uint32_t root = facts_.root_of[local];

        if (root != none && facts_.paths[root].tracked &&
            (state_.paths[root] & place_state::available) != 0 && is_linear(decl.type)) {
            error(
                code::unconsumed,
                span_,
                describe_local(mir::LocalId{local}) +
                    " is linear and is still available when the function returns"
            );
            continue;
        }

        if (root == none || !facts_.paths[root].tracked ||
            (state_.paths[root] & place_state::available) == 0 || !certainly_drops(decl.type, 0)) {
            continue;
        }

        error(
            code::leak,
            span_,
            describe_local(mir::LocalId{local}) + " is still owned when the function returns"
        );
    }
}

}
