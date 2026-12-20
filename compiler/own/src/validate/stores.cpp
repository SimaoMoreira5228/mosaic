#include <algorithm>
#include <span>

#include "types/adt/view_shape.hpp"
#include "validate/validator.hpp"

namespace mosaic::own {

namespace {

constexpr int max_store_depth = 6;

}

sema::TypeRef Validator::place_type(const mir::Place& place) const {
    const auto projections = body_.projections_of(place);
    return projections.empty() ? body_.locals[place.local.value].type : projections.back().type;
}

bool Validator::stores_through(const mir::Operand& operand) const {
    if (operand.kind == mir::OperandKind::Constant) {
        return false;
    }

    const sema::TypeRef type = place_type(operand.place);
    return body_.types.kind(type) == sema::TypeKind::RefMut && holds(body_.types.inner(type), 0);
}

bool Validator::can_hold(sema::TypeRef container, sema::TypeRef value, int depth) const {
    if (depth >= max_store_depth) {
        return false;
    }
    if (container == value) {
        return true;
    }

    const sema::TypeTable& types = body_.types;
    const bool both_references =
        sema::is_reference(types.kind(container)) && sema::is_reference(types.kind(value));
    if (both_references && types.inner(container) == types.inner(value)) {
        return true;
    }

    switch (types.kind(container)) {
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::Slice:
    case sema::TypeKind::SliceMut:
    case sema::TypeKind::Array:
        return can_hold(types.element(container), value, depth + 1);
    case sema::TypeKind::Distinct:
        return can_hold(types.underlying(container), value, depth + 1);
    case sema::TypeKind::Adt:
        return adt_can_hold(container, value, depth);
    default:
        return false;
    }
}

bool Validator::adt_can_hold(sema::TypeRef container, sema::TypeRef value, int depth) const {
    for (const sema::TypeRef arg : body_.types.args(container)) {
        if (can_hold(arg, value, depth + 1)) {
            return true;
        }
    }

    const sema::AdtInfo* info = typed_.adts.find(body_.types.adt_def(container));
    if (info == nullptr) {
        return false;
    }

    const auto any_payload = [&](std::span<const sema::Payload> payloads) {
        return std::ranges::any_of(payloads, [&](const sema::Payload& payload) {
            return can_hold(payload.type, value, depth + 1);
        });
    };

    if (!info->is_enum) {
        return any_payload(typed_.adts.fields(*info));
    }

    return std::ranges::any_of(
        typed_.adts.variants_of(*info),
        [&](const sema::VariantInfo& variant) {
            return any_payload(typed_.adts.payload(variant));
        }
    );
}

void Validator::stage_stores(const mir::Call& call) {
    staged_stores_.clear();

    const auto args = body_.operands_of(call.args);
    for (const mir::Operand& target : args) {
        if (!stores_through(target)) {
            continue;
        }

        std::vector<std::uint32_t> receivers;
        const std::uint32_t own_slot = holder(target.place.local);
        const mir::LocalDecl& decl = body_.locals[target.place.local.value];
        if (own_slot != none && (decl.kind == mir::LocalKind::Arg || decl.has_name)) {
            receivers.push_back(own_slot);
        }

        for (std::uint32_t id = 0; own_slot != none && id < facts_.loan_statement.size(); ++id) {
            const mir::Place* borrowed = nullptr;
            bool exclusive = false;
            const bool held = ((loan_state_[own_slot * words_ + id / 64] >> (id % 64)) & 1U) != 0;
            if (held && loan_of(id, borrowed, exclusive) && holder(borrowed->local) != none) {
                receivers.push_back(holder(borrowed->local));
            }
        }

        const sema::TypeRef pointee = body_.types.inner(place_type(target.place));
        for (const mir::Operand& source : args) {
            if (source.kind == mir::OperandKind::Constant || &source == &target) {
                continue;
            }

            const std::uint32_t slot = holder(source.place.local);
            if (slot == none || !can_hold(pointee, place_type(source.place), 0)) {
                continue;
            }

            for (const std::uint32_t receiver : receivers) {
                StagedStore staged;
                staged.receiver = receiver;
                staged.loans.assign(
                    loan_state_.begin() + static_cast<std::ptrdiff_t>(slot * words_),
                    loan_state_.begin() + static_cast<std::ptrdiff_t>((slot + 1) * words_)
                );
                staged_stores_.push_back(std::move(staged));
            }
        }
    }
}

void Validator::commit_stores() {
    for (const StagedStore& staged : staged_stores_) {
        for (std::size_t w = 0; w < words_; ++w) {
            loan_state_[staged.receiver * words_ + w] |= staged.loans[w];
        }
    }
    staged_stores_.clear();
}

void Validator::check_stored_loans_outlive() {
    for (std::uint32_t arg = 1; arg <= body_.arg_count; ++arg) {
        const std::uint32_t slot = holder(mir::LocalId{arg});
        if (slot == none || body_.types.kind(body_.locals[arg].type) != sema::TypeKind::RefMut) {
            continue;
        }

        for (std::uint32_t id = 0; id < facts_.loan_statement.size(); ++id) {
            const mir::Place* borrowed = nullptr;
            bool exclusive = false;
            const bool held = ((loan_state_[slot * words_ + id / 64] >> (id % 64)) & 1U) != 0;
            if (held && loan_of(id, borrowed, exclusive) && owns(*borrowed)) {
                fail("a reference to the callee frame is stored through a parameter");
            }
        }
    }
}

bool Validator::can_own_storage(sema::TypeRef type, int depth) const {
    if (depth >= max_store_depth) {
        return true;
    }

    const sema::TypeKind kind = body_.types.kind(type);
    if (sema::is_primitive(kind) && kind != sema::TypeKind::String) {
        return false;
    }

    switch (kind) {
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::Slice:
    case sema::TypeKind::SliceMut:
        return false;
    case sema::TypeKind::Param: {
        const sema::TypeNode node = body_.types.node(type);
        if (node.b >= typed_.units.size()) {
            return true;
        }
        const std::vector<std::uint8_t>& bounds = typed_.units[node.b].view_bounds;
        return node.a >= bounds.size() || bounds[node.a] != 0;
    }
    case sema::TypeKind::Distinct:
        return can_own_storage(body_.types.underlying(type), depth + 1);
    case sema::TypeKind::Adt:
        return adt_can_own_storage(type, depth);
    default:
        return true;
    }
}

bool Validator::adt_can_own_storage(sema::TypeRef type, int depth) const {
    for (const sema::TypeRef arg : body_.types.args(type)) {
        if (can_own_storage(arg, depth + 1)) {
            return true;
        }
    }

    const sema::AdtInfo* info = typed_.adts.find(body_.types.adt_def(type));
    if (info == nullptr || info->is_union) {
        return true;
    }

    const auto any_payload = [&](std::span<const sema::Payload> payloads) {
        return std::ranges::any_of(payloads, [&](const sema::Payload& payload) {
            return can_own_storage(payload.type, depth + 1);
        });
    };

    if (!info->is_enum) {
        return any_payload(typed_.adts.fields(*info));
    }

    return std::ranges::any_of(
        typed_.adts.variants_of(*info),
        [&](const sema::VariantInfo& variant) {
            return any_payload(typed_.adts.payload(variant));
        }
    );
}

bool Validator::callee_borrows_storage(const mir::Call& call) const {
    if (summaries_ == nullptr || call.callee.kind != mir::CalleeKind::Direct) {
        return true;
    }
    const auto found = summaries_->find(call.callee.def.value);
    return found == summaries_->end() || found->second;
}

void Validator::release_non_owning_loans(const mir::Call& call, const mir::Place& dest) {
    const sema::TypeRef dest_type = place_type(dest);
    if (sema::view_shape(typed_, body_.types, dest_type) == sema::ViewShape::None) {
        return;
    }

    const bool value_view = !sema::view_contains_reference(typed_, body_.types, dest_type);
    std::vector<std::uint64_t> inherited(words_, 0);
    for (std::uint32_t id = 0; id < facts_.loan_statement.size(); ++id) {
        const mir::Place* borrowed = nullptr;
        bool exclusive = false;
        const bool held = ((incoming_[id / 64] >> (id % 64)) & 1U) != 0;
        if (!held || !loan_of(id, borrowed, exclusive)) {
            continue;
        }
        const sema::TypeRef borrowed_type = place_type(*borrowed);
        if (can_own_storage(borrowed_type, 0) && callee_borrows_storage(call)) {
            continue;
        }
        const sema::TypeKind borrowed_kind = body_.types.kind(borrowed_type);
        const bool view_handle = sema::is_reference(borrowed_kind) ||
            sema::is_slice(borrowed_kind) || borrowed_kind == sema::TypeKind::StringView ||
            borrowed_kind == sema::TypeKind::CStringView ||
            borrowed_kind == sema::TypeKind::ByteView;
        if (!value_view && !view_handle) {
            continue;
        }

        incoming_[id / 64] &= ~(std::uint64_t{1} << (id % 64));
        const std::uint32_t slot = holder(borrowed->local);
        for (std::size_t w = 0; slot != none && w < words_; ++w) {
            inherited[w] |= loan_state_[slot * words_ + w];
        }
    }

    for (std::size_t w = 0; w < words_; ++w) {
        incoming_[w] |= inherited[w];
    }
}

}
