#include <span>
#include <variant>

#include "analyze/analyzer.hpp"
#include "analyze/bits.hpp"
#include "analyze/walk.hpp"
#include "borrow_origin.hpp"

namespace mosaic::own {

void Analyzer::transfer(const mir::Statement& statement, std::uint32_t statement_id) {
    live_ready_ = false;
    exclude_ = none;

    if (const auto* assign = std::get_if<mir::Assign>(&statement.data)) {
        transfer_assign(*assign, statement_id);
    } else if (const auto* event = std::get_if<mir::ObligationEvent>(&statement.data)) {
        transfer_event(*event);
    } else if (const auto* drop = std::get_if<mir::DropIfAvailable>(&statement.data)) {
        transfer_drop(*drop, statement_id);
    } else if (const auto* require = std::get_if<mir::RequireConsumed>(&statement.data)) {
        transfer_require(*require);
    } else if (const auto* mark = std::get_if<mir::MarkConsumed>(&statement.data)) {
        transfer_mark(*mark);
    } else if (const auto* dead = std::get_if<mir::StorageDead>(&statement.data)) {
        transfer_storage_dead(*dead);
    }
}

void Analyzer::transfer(const mir::Terminator& terminator) {
    live_ready_ = false;
    exclude_ = none;
    bit_zero(incoming_.data(), facts_.loan_words);

    if (const auto* branch = std::get_if<mir::Branch>(&terminator.data)) {
        use_operand(branch->condition);
    } else if (const auto* select = std::get_if<mir::Switch>(&terminator.data)) {
        use_operand(select->discriminant);
    } else if (const auto* call = std::get_if<mir::Call>(&terminator.data)) {
        transfer_call(*call);
    } else if (const auto* checked = std::get_if<mir::Checked>(&terminator.data)) {
        if (checked->dest.projections.empty()) {
            exclude_ = checked->dest.local.value;
        }
        use_operand(checked->lhs);
        use_operand(checked->rhs);
        assign_dest(checked->dest, !checked->dest.projections.empty());
    } else if (std::holds_alternative<mir::Return>(terminator.data)) {
        transfer_return();
    }
}

void Analyzer::transfer_assign(const mir::Assign& assign, std::uint32_t statement_id) {
    bit_zero(incoming_.data(), facts_.loan_words);
    exclude_ = assign.dest.projections.empty() ? assign.dest.local.value : none;

    transfer_rvalue(assign.value, statement_id);
    assign_dest(assign.dest, !assign.dest.projections.empty());
}

void Analyzer::transfer_rvalue(const mir::Rvalue& value, std::uint32_t statement_id) {
    if (const auto* borrow = std::get_if<mir::Borrow>(&value)) {
        if (borrow->kind == mir::BorrowKind::Raw) {
            read_place(borrow->place, Access::Read, true);
            return;
        }
        borrow_place(borrow->place, borrow->kind == mir::BorrowKind::Mut, statement_id);
        return;
    }

    if (const auto* discriminant = std::get_if<mir::Discriminant>(&value)) {
        read_place(discriminant->place, Access::Read, false);
        return;
    }

    if (const auto* len = std::get_if<mir::Len>(&value)) {
        read_place(len->place, Access::Read, false);
        return;
    }

    if (const auto* slice = std::get_if<mir::Subslice>(&value)) {
        use_operand(slice->lower);
        use_operand(slice->upper);
        if (views_pointee(slice->place)) {
            gather_loans(slice->place);
            read_place(slice->place, Access::Read, true);
            return;
        }
        borrow_place(slice->place, slice->is_mut, statement_id);
        return;
    }

    if (const auto* aggregate = std::get_if<mir::Aggregate>(&value)) {
        if (aggregate->kind == mir::AggregateKind::Closure && report_) {
            reject_linear_move_captures(*aggregate);
        }
    }

    each_rvalue_operand(*body_, value, [&](const mir::Operand& operand) {
        use_operand(operand);
    });
}

void Analyzer::reject_linear_move_captures(const mir::Aggregate& closure) {
    const sema::ClosureInfo& info = env_.typed.closures.info(body_->types.node(closure.type).a);
    if (!info.is_move || info.is_once) {
        return;
    }

    for (const sema::Capture& capture : env_.typed.closures.captures_of(info)) {
        if (!is_linear(capture.type)) {
            continue;
        }

        error(
            code::unconsumed,
            span_,
            "`" + std::string(env_.interner.resolve(capture.name)) +
                "` is linear and a closure cannot consume a captured value, so capturing it by "
                "move would lose it; pass it to the call as an argument instead"
        );
    }
}

void Analyzer::use_operand(const mir::Operand& operand, bool gather) {
    if (operand.kind == mir::OperandKind::Constant) {
        return;
    }

    if (gather) {
        gather_loans(operand.place);
    }
    if (operand.kind == mir::OperandKind::Copy) {
        read_place(operand.place, Access::Read, true);
        return;
    }
    move_place(operand.place, operand.kind == mir::OperandKind::Destructure);
}

void Analyzer::gather_loans(const mir::Place& place) {
    const std::uint32_t holder = facts_.holder_of[place.local.value];
    if (holder == none) {
        return;
    }

    const std::size_t words = facts_.loan_words;
    static_cast<void>(bit_merge(incoming_.data(), state_.loans.data() + (holder * words), words));
}

void Analyzer::borrow_place(const mir::Place& place, bool exclusive, std::uint32_t statement_id) {
    read_place(place, exclusive ? Access::MutBorrow : Access::SharedBorrow, true);

    const std::uint32_t loan = facts_.loan_of_statement[statement_id];
    if (loan != none) {
        bit_set(incoming_.data(), loan);
    }

    gather_loans(place);
}

void Analyzer::assign_dest(const mir::Place& dest, bool wide) {
    write_place(dest, !wide);

    const std::uint32_t holder = facts_.holder_of[dest.local.value];
    if (holder == none) {
        return;
    }

    const std::size_t words = facts_.loan_words;
    std::uint64_t* target = state_.loans.data() + (holder * words);
    if (wide) {
        static_cast<void>(bit_merge(target, incoming_.data(), words));
    } else {
        bit_copy(target, incoming_.data(), words);
    }
}

std::uint8_t Analyzer::subtree_states(std::uint32_t path) const {
    std::uint8_t states = 0;
    for (std::uint32_t i = path; i < facts_.paths[path].end; ++i) {
        if (facts_.paths[i].tracked) {
            states |= state_.paths[i];
        }
    }
    return states == 0 ? place_state::available : states;
}

void Analyzer::set_subtree(std::uint32_t path, std::uint8_t value) {
    for (std::uint32_t i = path; i < facts_.paths[path].end; ++i) {
        if (facts_.paths[i].tracked) {
            state_.paths[i] = value;
        }
    }
}

void Analyzer::read_place(const mir::Place& place, Access access, bool deep) {
    const Resolved resolved = resolve(place);

    if (report_) {
        check_available(resolved, place, deep);
        check_conflict(place, access, false);
    }
}

void Analyzer::move_place(const mir::Place& place, bool destructure) {
    const Resolved resolved = resolve(place);

    if (resolved.indirect) {
        if (report_) {
            error(
                code::move_out,
                span_,
                "cannot move out of " + describe(place) + " because it is behind a reference"
            );
        }
        return;
    }

    if (report_) {
        check_available(resolved, place, true);
        if (!destructure) {
            check_partial_move(resolved.path, place);
        }
        check_conflict(place, Access::Move, false);
    }

    set_subtree(resolved.path, place_state::moved);

    const std::uint32_t holder = facts_.holder_of[place.local.value];
    if (holder != none && place.projections.empty()) {
        bit_zero(
            state_.loans.data() + (std::size_t{holder} * facts_.loan_words),
            facts_.loan_words
        );
    }
}

void Analyzer::write_place(const mir::Place& place, bool whole) {
    const Resolved resolved = resolve(place);

    if (report_) {
        check_conflict(place, Access::Write, whole);
        if (resolved.indirect) {
            check_available(resolved, place, false);
        } else {
            check_parents(resolved.path, place);
        }
    }

    if (!resolved.indirect) {
        set_subtree(resolved.path, place_state::available);
    }
}

void Analyzer::transfer_event(const mir::ObligationEvent& event) {
    std::uint8_t& state = state_.obligations[event.id.value];

    if (event.action != mir::ObligationAction::Register) {
        state = obligation_state::idle;
        return;
    }

    state = obligation_state::pending;
}

void Analyzer::transfer_drop(const mir::DropIfAvailable& drop, std::uint32_t statement_id) {
    const mir::Place& place = drop.place;
    const Resolved resolved = resolve(place);
    if (resolved.indirect) {
        return;
    }

    const std::uint8_t states = subtree_states(resolved.path);
    const bool live = (states & place_state::available) != 0;

    DropMode mode = DropMode::Never;
    if (states == place_state::available) {
        mode = DropMode::Always;
    } else if (live) {
        mode = DropMode::Dynamic;
    }

    if (report_) {
        facts_.drops[statement_id] = mode;

        if (live) {
            check_conflict(place, Access::Drop, false);
        }
        if (live || !place.projections.empty()) {
            check_drop_complete(resolved, drop, mode);
        }
    }

    if (!live) {
        return;
    }

    for (std::uint32_t i = resolved.path; i < facts_.paths[resolved.path].end; ++i) {
        std::uint8_t& state = state_.paths[i];
        if (!facts_.paths[i].tracked) {
            continue;
        }

        if (!drop.run_glue) {
            state = place_state::consumed;
        } else if ((state & place_state::available) != 0) {
            state = static_cast<std::uint8_t>(
                (state & ~place_state::available) | place_state::consumed
            );
        }
    }
}

void Analyzer::transfer_storage_dead(const mir::StorageDead& dead) {
    if (report_) {
        check_conflict(dead.place, Access::ScopeEnd, false);
    }
}

void Analyzer::transfer_call(const mir::Call& call) {
    if (call.dest.projections.empty()) {
        exclude_ = call.dest.local.value;
    }

    if (report_) {
        check_activation(call);
    }

    collect_stores(call);

    const ResultOrigins origins = call_result_origins(*body_, env_, call);
    if (call.callee.kind == mir::CalleeKind::Indirect) {
        use_operand(call.callee.value, origins.callee_value);
    }
    const std::span<const mir::Operand> args = body_->operands_of(call.args);
    for (std::uint32_t i = 0; i < args.size(); ++i) {
        use_operand(args[i], origins.includes_argument(i));
    }
    release_non_owning_loans(call, call.dest);
    assign_dest(call.dest, !call.dest.projections.empty());
    apply_stores();
}

void Analyzer::transfer_return() {
    if (!report_) {
        return;
    }

    check_leaks();
    check_stored_loans_outlive();

    const std::uint32_t holder = facts_.holder_of[mir::Body::return_local.value];
    if (holder == none) {
        return;
    }

    const std::size_t words = facts_.loan_words;
    const std::uint32_t real_loans = static_cast<std::uint32_t>(loans_.size());
    const ReturnOrigin origin = return_origin(*body_, env_);
    bit_each(state_.loans.data() + (holder * words), words, [&](std::uint32_t id) {
        if (is_param_loan(id, real_loans)) {
            if (origin.constrained && param_loan_local(id, real_loans) != origin.designated) {
                error(
                    code::borrow_escape,
                    span_,
                    "returns a view borrowed from " +
                        describe_local(param_loan_local(id, real_loans)) +
                        "; the result must borrow only from " + describe_local(origin.designated)
                );
            }
            return;
        }

        const Loan& loan = loans_[id];
        if (owns_storage(loan.place)) {
            report_escape(id);
        }
    });
}

bool Analyzer::views_pointee(const mir::Place& place) const {
    const auto projections = body_->projections_of(place);
    const sema::TypeRef type =
        projections.empty() ? body_->locals[place.local.value].type : projections.back().type;
    const sema::TypeKind type_kind = body_->types.kind(type);
    return sema::is_slice(type_kind) || type_kind == sema::TypeKind::StringView ||
        type_kind == sema::TypeKind::ByteView || sema::is_reference(type_kind);
}

bool Analyzer::owns_storage(const mir::Place& place) const {
    sema::TypeRef current = body_->locals[place.local.value].type;

    for (const mir::Projection& projection : body_->projections_of(place)) {
        const sema::TypeKind current_kind = body_->types.kind(current);
        const bool through_view = projection.kind == mir::ProjectionKind::Index &&
            (sema::is_slice(current_kind) || current_kind == sema::TypeKind::StringView ||
             current_kind == sema::TypeKind::ByteView);
        if (projection.kind == mir::ProjectionKind::Deref || through_view) {
            return false;
        }
        current = projection.type;
    }
    return true;
}

}
