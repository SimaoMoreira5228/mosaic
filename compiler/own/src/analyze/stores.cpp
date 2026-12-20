#include <algorithm>

#include "analyze/analyzer.hpp"
#include "analyze/bits.hpp"
#include "borrow_origin.hpp"
#include "types/adt/view_shape.hpp"

namespace mosaic::own {

namespace {

constexpr std::size_t max_store_depth = 6;

}

bool Analyzer::is_store_target(const mir::Operand& operand) const {
    if (operand.kind == mir::OperandKind::Constant) {
        return false;
    }

    const sema::TypeRef type = place_type(operand.place);
    if (body_->types.kind(type) != sema::TypeKind::RefMut) {
        return false;
    }
    return holds_refs(body_->types.inner(type), 0);
}

sema::TypeRef Analyzer::place_type(const mir::Place& place) const {
    const auto projections = body_->projections_of(place);
    if (projections.empty()) {
        return body_->locals[place.local.value].type;
    }
    return projections.back().type;
}

bool Analyzer::may_contain(sema::TypeRef holder, sema::TypeRef value, std::size_t depth) const {
    if (depth >= max_store_depth) {
        return false;
    }

    const sema::TypeTable& types = body_->types;
    if (holder == value) {
        return true;
    }

    const sema::TypeKind value_kind = types.kind(value);
    const sema::TypeKind holder_kind = types.kind(holder);
    const bool both_references = sema::is_reference(value_kind) && sema::is_reference(holder_kind);
    if (both_references && types.inner(holder) == types.inner(value)) {
        return true;
    }

    switch (holder_kind) {
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::Slice:
    case sema::TypeKind::SliceMut:
    case sema::TypeKind::Array:
        return may_contain(types.element(holder), value, depth + 1);
    case sema::TypeKind::Distinct:
        return may_contain(types.underlying(holder), value, depth + 1);
    case sema::TypeKind::Adt:
        return adt_may_contain(holder, value, depth);
    default:
        return false;
    }
}

bool Analyzer::adt_may_contain(sema::TypeRef holder, sema::TypeRef value, std::size_t depth) const {
    for (const sema::TypeRef arg : body_->types.args(holder)) {
        if (may_contain(arg, value, depth + 1)) {
            return true;
        }
    }

    const sema::AdtInfo* info = env_.typed.adts.find(body_->types.adt_def(holder));
    if (info == nullptr) {
        return false;
    }

    const auto any_payload = [&](std::span<const sema::Payload> payloads) {
        return std::ranges::any_of(payloads, [&](const sema::Payload& payload) {
            return may_contain(payload.type, value, depth + 1);
        });
    };

    if (!info->is_enum) {
        return any_payload(env_.typed.adts.fields(*info));
    }

    return std::ranges::any_of(
        env_.typed.adts.variants_of(*info),
        [&](const sema::VariantInfo& variant) {
            return any_payload(env_.typed.adts.payload(variant));
        }
    );
}

void Analyzer::collect_stores(const mir::Call& call) {
    store_edges_.clear();
    store_pool_.clear();

    const auto args = body_->operands_of(call.args);
    for (const mir::Operand& target : args) {
        if (!is_store_target(target)) {
            continue;
        }

        const sema::TypeRef pointee = body_->types.inner(place_type(target.place));
        const std::size_t first_edge = store_edges_.size();
        collect_store_holders(target);

        for (const mir::Operand& source : args) {
            if (source.kind == mir::OperandKind::Constant || &source == &target) {
                continue;
            }

            const std::uint32_t holder = facts_.holder_of[source.place.local.value];
            if (holder == none || !may_contain(pointee, place_type(source.place), 0)) {
                continue;
            }

            const std::size_t offset = store_pool_.size();
            const std::size_t base = static_cast<std::size_t>(holder) * facts_.loan_words;
            const std::uint64_t* held = state_.loans.data() + base;
            store_pool_.insert(store_pool_.end(), held, held + facts_.loan_words);
            queue_store_edges(first_edge, offset);
        }
        discard_store_templates(first_edge);
    }
}

void Analyzer::collect_store_holders(const mir::Operand& target) {
    const std::uint32_t holder = facts_.holder_of[target.place.local.value];
    if (holder == none) {
        return;
    }

    const mir::LocalDecl& decl = body_->local(target.place.local);
    if (decl.kind == mir::LocalKind::Arg || decl.has_name) {
        store_edges_.push_back(StoreEdge{.target = holder, .offset = none});
    }

    const std::size_t base = static_cast<std::size_t>(holder) * facts_.loan_words;
    const std::uint64_t* held = state_.loans.data() + base;
    bit_each(held, facts_.loan_words, [&](std::uint32_t loan) {
        if (is_param_loan(loan, loans_.size())) {
            return;
        }
        const std::uint32_t owner = facts_.holder_of[loans_[loan].place.local.value];
        if (owner != none) {
            store_edges_.push_back(StoreEdge{.target = owner, .offset = none});
        }
    });
}

void Analyzer::queue_store_edges(std::size_t first_edge, std::size_t offset) {
    const std::size_t count = store_edges_.size();
    for (std::size_t i = first_edge; i < count; ++i) {
        if (store_edges_[i].offset == none) {
            store_pending_.push_back(StoreEdge{.target = store_edges_[i].target, .offset = offset});
        }
    }
}

void Analyzer::discard_store_templates(std::size_t first_edge) {
    store_edges_.resize(first_edge);
    store_edges_.insert(store_edges_.end(), store_pending_.begin(), store_pending_.end());
    store_pending_.clear();
}

void Analyzer::apply_stores() {
    for (const StoreEdge& edge : store_edges_) {
        const std::size_t base = static_cast<std::size_t>(edge.target) * facts_.loan_words;
        std::uint64_t* held = state_.loans.data() + base;
        static_cast<void>(bit_merge(held, store_pool_.data() + edge.offset, facts_.loan_words));
    }
}

void Analyzer::check_stored_loans_outlive() {
    for (std::uint32_t arg = 1; arg <= body_->arg_count; ++arg) {
        const mir::LocalId local{arg};
        const std::uint32_t holder = facts_.holder_of[arg];
        if (holder == none ||
            body_->types.kind(body_->local(local).type) != sema::TypeKind::RefMut) {
            continue;
        }

        const std::size_t words = facts_.loan_words;
        bit_each(state_.loans.data() + (holder * words), words, [&](std::uint32_t id) {
            if (is_param_loan(id, loans_.size())) {
                return;
            }
            if (owns_storage(loans_[id].place)) {
                report_stored_escape(id, local);
            }
        });
    }
}

void Analyzer::report_stored_escape(std::uint32_t id, mir::LocalId target) {
    const Loan& loan = loans_[id];
    const base::Span borrowed =
        body_->statements[mir::List<mir::Statement>{loan.statement, 1}][0].span;

    error(
        code::borrow_escape,
        borrowed,
        "stores a reference to " + describe_local(loan.place.local) + " through " +
            describe_local(target) + ", which outlives the function"
    );
    note(span_, "the function returns here while the reference is still stored");
}

bool Analyzer::may_own_storage(sema::TypeRef type, std::size_t depth) const {
    if (depth >= max_store_depth) {
        return true;
    }

    const sema::TypeTable& types = body_->types;
    const sema::TypeKind type_kind = types.kind(type);
    if (sema::is_primitive(type_kind) && type_kind != sema::TypeKind::String) {
        return false;
    }

    switch (type_kind) {
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::Slice:
    case sema::TypeKind::SliceMut:
        return false;
    case sema::TypeKind::Param: {
        const sema::TypeNode node = types.node(type);
        if (node.b >= env_.typed.units.size()) {
            return true;
        }
        const std::vector<std::uint8_t>& bounds = env_.typed.units[node.b].view_bounds;
        return node.a >= bounds.size() || bounds[node.a] != 0;
    }
    case sema::TypeKind::Distinct:
        return may_own_storage(types.underlying(type), depth + 1);
    case sema::TypeKind::Adt:
        return adt_may_own_storage(type, depth);
    default:
        return true;
    }
}

bool Analyzer::adt_may_own_storage(sema::TypeRef type, std::size_t depth) const {
    for (const sema::TypeRef arg : body_->types.args(type)) {
        if (may_own_storage(arg, depth + 1)) {
            return true;
        }
    }

    const sema::AdtInfo* info = env_.typed.adts.find(body_->types.adt_def(type));
    if (info == nullptr || info->is_union) {
        return true;
    }

    const auto any_payload = [&](std::span<const sema::Payload> payloads) {
        return std::ranges::any_of(payloads, [&](const sema::Payload& payload) {
            return may_own_storage(payload.type, depth + 1);
        });
    };

    if (!info->is_enum) {
        return any_payload(env_.typed.adts.fields(*info));
    }

    return std::ranges::any_of(
        env_.typed.adts.variants_of(*info),
        [&](const sema::VariantInfo& variant) {
            return any_payload(env_.typed.adts.payload(variant));
        }
    );
}

bool Analyzer::callee_borrows_storage(const mir::Call& call) const {
    if (summaries_ == nullptr || call.callee.kind != mir::CalleeKind::Direct) {
        return true;
    }
    const auto found = summaries_->find(call.callee.def.value);
    return found == summaries_->end() || found->second;
}

void Analyzer::release_non_owning_loans(const mir::Call& call, const mir::Place& dest) {
    const sema::TypeRef dest_type = place_type(dest);
    if (sema::view_shape(env_.typed, body_->types, dest_type) == sema::ViewShape::None) {
        return;
    }

    const bool value_view = !sema::view_contains_reference(env_.typed, body_->types, dest_type);
    const std::size_t words = facts_.loan_words;
    release_scratch_.assign(words, 0);

    bit_each(incoming_.data(), words, [&](std::uint32_t id) {
        if (is_param_loan(id, loans_.size())) {
            return;
        }
        const mir::Place& borrowed = loans_[id].place;
        const sema::TypeRef borrowed_type = place_type(borrowed);
        if (may_own_storage(borrowed_type, 0) && callee_borrows_storage(call)) {
            return;
        }
        const sema::TypeKind borrowed_kind = body_->types.kind(borrowed_type);
        const bool view_handle = sema::is_reference(borrowed_kind) ||
            sema::is_slice(borrowed_kind) || borrowed_kind == sema::TypeKind::StringView ||
            borrowed_kind == sema::TypeKind::CStringView ||
            borrowed_kind == sema::TypeKind::ByteView;
        if (!value_view && !view_handle) {
            return;
        }

        bit_clear(incoming_.data(), id);
        const std::uint32_t holder = facts_.holder_of[borrowed.local.value];
        if (holder != none) {
            static_cast<void>(
                bit_merge(release_scratch_.data(), state_.loans.data() + (holder * words), words)
            );
        }
    });

    static_cast<void>(bit_merge(incoming_.data(), release_scratch_.data(), words));
}

}
