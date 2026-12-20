#include <algorithm>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "validate/validator.hpp"

namespace mosaic::own {

namespace {

constexpr int max_type_depth = 8;

}

void Validator::fail(std::string message) {
    errors_.push_back(
        ValidationError{.block = block_, .statement = index_, .message = std::move(message)}
    );
}

bool Validator::holds(sema::TypeRef type, int depth) const {
    if (depth >= max_type_depth) {
        return false;
    }

    switch (body_.types.kind(type)) {
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::Slice:
    case sema::TypeKind::SliceMut:
    case sema::TypeKind::StringView:
    case sema::TypeKind::CStringView:
    case sema::TypeKind::ByteView:
    case sema::TypeKind::Closure:
        return true;
    case sema::TypeKind::Fn:
    case sema::TypeKind::FnOnce:
        return false;
    case sema::TypeKind::Distinct:
        return holds(body_.types.underlying(type), depth + 1);
    case sema::TypeKind::Array:
        return holds(body_.types.element(type), depth + 1);
    case sema::TypeKind::Adt: {
        if (uses_parameters(type, depth)) {
            for (const sema::TypeRef arg : body_.types.args(type)) {
                if (holds(arg, depth + 1)) {
                    return true;
                }
            }
        }
        return declared_payloads_hold(type, depth);
    }
    default:
        return false;
    }
}

bool Validator::uses_parameters(sema::TypeRef type, int depth) const {
    const sema::AdtInfo* info = typed_.adts.find(body_.types.adt_def(type));
    if (info == nullptr) {
        return true;
    }

    if (!info->is_enum) {
        return std::ranges::any_of(typed_.adts.fields(*info), [&](const sema::Payload& field) {
            return mentions_parameter(field.type, depth + 1);
        });
    }

    for (const sema::VariantInfo& variant : typed_.adts.variants_of(*info)) {
        for (const sema::Payload& payload : typed_.adts.payload(variant)) {
            if (mentions_parameter(payload.type, depth + 1)) {
                return true;
            }
        }
    }
    return false;
}

bool Validator::mentions_parameter(sema::TypeRef type, int depth) const {
    if (depth >= max_type_depth) {
        return true;
    }

    const sema::TypeTable& types = body_.types;
    switch (types.kind(type)) {
    case sema::TypeKind::Param:
    case sema::TypeKind::SelfParam:
    case sema::TypeKind::Fn:
    case sema::TypeKind::FnOnce:
    case sema::TypeKind::Closure:
    case sema::TypeKind::Infer:
        return true;
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::Raw:
    case sema::TypeKind::Slice:
    case sema::TypeKind::SliceMut:
    case sema::TypeKind::Array:
        return mentions_parameter(types.element(type), depth + 1);
    case sema::TypeKind::Distinct:
        return mentions_parameter(types.underlying(type), depth + 1);
    case sema::TypeKind::Adt:
        return std::ranges::any_of(types.args(type), [&](sema::TypeRef arg) {
            return mentions_parameter(arg, depth + 1);
        });
    default:
        return false;
    }
}

bool Validator::declared_payloads_hold(sema::TypeRef type, int depth) const {
    const sema::AdtInfo* info = typed_.adts.find(body_.types.adt_def(type));
    if (info == nullptr) {
        return false;
    }

    const auto any_holds = [&](std::span<const sema::Payload> payloads) {
        return std::ranges::any_of(payloads, [&](const sema::Payload& payload) {
            return holds(payload.type, depth + 1);
        });
    };

    if (!info->is_enum) {
        return any_holds(typed_.adts.fields(*info));
    }

    return std::ranges::any_of(
        typed_.adts.variants_of(*info),
        [&](const sema::VariantInfo& variant) {
            return any_holds(typed_.adts.payload(variant));
        }
    );
}

bool Validator::well_formed() {
    const std::size_t blocks = body_.blocks.size();
    paths_ = facts_.paths.size();
    obligations_ = body_.obligations.size();
    holders_ = facts_.holders.size();
    words_ = facts_.loan_words;
    holder_words_ = (holders_ + 63) / 64;

    const bool sizes = facts_.reachable.size() == blocks &&
        facts_.path_entry.size() == blocks * paths_ &&
        facts_.obligation_entry.size() == blocks * obligations_ &&
        facts_.loan_entry.size() == blocks * holders_ * words_ &&
        facts_.root_of.size() == body_.locals.size() &&
        facts_.holder_of.size() == body_.locals.size() &&
        facts_.drops.size() == body_.statements.size();
    if (!sizes) {
        fail("annotation tables do not match the body");
        return false;
    }

    for (std::uint32_t local = 0; local < body_.locals.size(); ++local) {
        const bool expected = holds(body_.locals[local].type, 0);
        if (expected != (facts_.holder_of[local] != none)) {
            fail("holder table disagrees with local types");
            return false;
        }
    }

    for (std::uint32_t i = 0; i < paths_; ++i) {
        const PathNode& node = facts_.paths[i];
        const bool nested = node.end > i && node.end <= paths_;
        if (!nested || (node.parent != none && node.parent >= i)) {
            fail("path table is not a preorder forest");
            return false;
        }
    }
    return true;
}

std::uint32_t Validator::path_of(const mir::Place& place, bool& indirect) {
    std::uint32_t current = facts_.root_of[place.local.value];
    indirect = false;

    for (const mir::Projection& projection : body_.projections_of(place)) {
        if (projection.kind == mir::ProjectionKind::Deref ||
            projection.kind == mir::ProjectionKind::Index) {
            indirect = true;
            return current;
        }

        std::uint32_t next = none;
        for (std::uint32_t i = current + 1; i < facts_.paths[current].end; ++i) {
            const PathNode& node = facts_.paths[i];
            if (node.parent == current && node.kind == projection.kind &&
                node.value == projection.value) {
                next = i;
                break;
            }
        }

        if (next == none) {
            fail("place has no path in the annotation");
            return current;
        }
        current = next;
    }
    return current;
}

std::uint8_t Validator::union_of(std::uint32_t path) const {
    std::uint8_t result = 0;
    for (std::uint32_t i = path; i < facts_.paths[path].end; ++i) {
        if (facts_.paths[i].tracked) {
            result |= path_state_[i];
        }
    }
    return result == 0 ? place_state::available : result;
}

std::uint32_t Validator::holder(mir::LocalId local) const {
    return facts_.holder_of[local.value];
}

bool Validator::loan_of(std::uint32_t id, const mir::Place*& place, bool& exclusive) const {
    const mir::List<mir::Statement> one{.start = facts_.loan_statement[id], .count = 1};
    const auto* assign = std::get_if<mir::Assign>(&body_.statements[one][0].data);
    if (assign == nullptr) {
        return false;
    }

    if (const auto* borrow = std::get_if<mir::Borrow>(&assign->value)) {
        place = &borrow->place;
        exclusive = borrow->kind == mir::BorrowKind::Mut;
        return true;
    }
    if (const auto* slice = std::get_if<mir::Subslice>(&assign->value)) {
        place = &slice->place;
        exclusive = slice->is_mut;
        return true;
    }
    return false;
}

bool Validator::views(const mir::Place& place) const {
    const auto projections = body_.projections_of(place);
    const sema::TypeRef type =
        projections.empty() ? body_.locals[place.local.value].type : projections.back().type;
    const sema::TypeKind kind = body_.types.kind(type);
    return sema::is_slice(kind) || kind == sema::TypeKind::StringView ||
        kind == sema::TypeKind::ByteView || sema::is_reference(kind);
}

bool Validator::owns(const mir::Place& place) const {
    sema::TypeRef current = body_.locals[place.local.value].type;

    for (const mir::Projection& projection : body_.projections_of(place)) {
        const sema::TypeKind current_kind = body_.types.kind(current);
        const bool view = projection.kind == mir::ProjectionKind::Index &&
            (sema::is_slice(current_kind) || current_kind == sema::TypeKind::StringView ||
             current_kind == sema::TypeKind::ByteView);
        if (projection.kind == mir::ProjectionKind::Deref || view) {
            return false;
        }
        current = projection.type;
    }
    return true;
}

bool Validator::conflicts(
    const mir::Place& borrowed,
    bool exclusive,
    const mir::Place& place,
    Use use,
    bool whole
) const {
    if (borrowed.local != place.local) {
        return false;
    }

    const bool writes = use == Use::MutBorrow || use == Use::Write || use == Use::Move ||
        use == Use::Drop || use == Use::ScopeEnd;
    if (!exclusive && !writes) {
        return false;
    }

    const auto lhs = body_.projections_of(borrowed);
    const auto rhs = body_.projections_of(place);
    const bool deref = std::ranges::any_of(lhs, [](const mir::Projection& projection) {
        return projection.kind == mir::ProjectionKind::Deref;
    });
    if (whole && deref) {
        return false;
    }

    for (std::size_t i = 0; i < std::min(lhs.size(), rhs.size()); ++i) {
        const bool fields =
            lhs[i].kind == mir::ProjectionKind::Field && rhs[i].kind == mir::ProjectionKind::Field;
        if (fields && lhs[i].value != rhs[i].value) {
            return false;
        }
    }
    return true;
}

void Validator::check_conflict(const mir::Place& place, Use use, bool whole) {
    if (facts_.loan_statement.empty()) {
        return;
    }

    const bool pins =
        use == Use::Move || use == Use::Write || use == Use::Drop || use == Use::ScopeEnd;
    conflict_loans_.assign(words_, 0);
    for (std::size_t slot = 0; slot < holders_; ++slot) {
        const bool alive = (after_[slot / 64] >> (slot % 64)) & 1U;
        const std::uint32_t local = facts_.holders[slot].value;
        if (!alive || local == exclude_ || (!pins && weak_[local] != 0)) {
            continue;
        }
        for (std::size_t w = 0; w < words_; ++w) {
            conflict_loans_[w] |= loan_state_[slot * words_ + w];
        }
    }

    for (std::uint32_t id = 0; id < facts_.loan_statement.size(); ++id) {
        if (((conflict_loans_[id / 64] >> (id % 64)) & 1U) == 0) {
            continue;
        }

        const mir::Place* borrowed = nullptr;
        bool exclusive = false;
        if (!loan_of(id, borrowed, exclusive)) {
            fail("loan does not point at a borrow");
            return;
        }

        if (use == Use::ScopeEnd && !owns(*borrowed)) {
            continue;
        }

        if (conflicts(*borrowed, exclusive, place, use, whole)) {
            fail("access conflicts with a live borrow");
            return;
        }
    }
}

std::vector<ValidationError> Validator::run() {
    if (body_.blocks.empty() || !well_formed()) {
        return errors_;
    }

    incoming_.assign(words_, 0);
    find_weak();
    liveness();
    check_entry();

    for (std::uint32_t id = 0; id < body_.blocks.size(); ++id) {
        if (facts_.reachable[id] != 0) {
            replay(id);
        }
    }
    return errors_;
}

void Validator::find_weak() {
    const std::size_t locals = body_.locals.size();
    std::vector<std::uint32_t> mentions(locals, 0);
    std::vector<std::uint32_t> moves(locals, 0);

    weak_.assign(locals, 0);
    captured_.assign(locals, 0);
    reserved_.assign(locals, 0);

    for (const mir::Obligation& obligation : body_.obligations) {
        if (obligation.kind == mir::ObligationKind::Drop || !obligation.has_call) {
            continue;
        }
        for (const mir::Operand& operand : body_.operands_of(obligation.args)) {
            if (operand.kind != mir::OperandKind::Constant) {
                weak_[operand.place.local.value] = 1;
                captured_[operand.place.local.value] = 1;
            }
        }
    }

    const auto count = [&](const mir::Place& place) {
        ++mentions[place.local.value];
        for (const mir::Projection& projection : body_.projections_of(place)) {
            if (projection.kind == mir::ProjectionKind::Index) {
                ++mentions[projection.value];
            }
        }
    };

    for (const mir::BasicBlock& block : body_.blocks) {
        for (const mir::Statement& statement : body_.statements_of(block)) {
            const auto* assign = std::get_if<mir::Assign>(&statement.data);
            if (assign == nullptr) {
                continue;
            }

            count(assign->dest);
            touches(assign->value, live_touched_);
            for (const Touch& touch : live_touched_) {
                count(*touch.place);
            }
        }

        touches(block.terminator, live_touched_);
        for (const Touch& touch : live_touched_) {
            count(*touch.place);
        }

        if (const auto* call = std::get_if<mir::Call>(&block.terminator.data)) {
            count(call->dest);
            for (const Touch& touch : live_touched_) {
                moves[touch.place->local.value] +=
                    touch.use == Use::Move && touch.place->projections.empty();
            }
        } else if (const auto* checked = std::get_if<mir::Checked>(&block.terminator.data)) {
            count(checked->dest);
        }
    }

    for (const mir::BasicBlock& block : body_.blocks) {
        for (const mir::Statement& statement : body_.statements_of(block)) {
            const auto* assign = std::get_if<mir::Assign>(&statement.data);
            const auto* borrow =
                assign == nullptr ? nullptr : std::get_if<mir::Borrow>(&assign->value);
            if (borrow == nullptr || borrow->kind != mir::BorrowKind::Mut ||
                !assign->dest.projections.empty()) {
                continue;
            }

            const std::uint32_t local = assign->dest.local.value;
            const mir::LocalDecl& decl = body_.locals[local];
            if (!decl.has_name && decl.kind == mir::LocalKind::Temp && mentions[local] == 2 &&
                moves[local] == 1) {
                reserved_[local] = 1;
                weak_[local] = 1;
            }
        }
    }
}

std::vector<ValidationError> validate(
    const mir::Body& body,
    const mir::Env& env,
    const Facts& facts,
    const ViewStorageSummaries* summaries
) {
    Validator validator(body, env, facts, summaries);
    return validator.run();
}
}
