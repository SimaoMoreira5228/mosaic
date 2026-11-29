#include <string>

#include "analyze/analyzer.hpp"
#include "analyze/bits.hpp"
#include "analyze/walk.hpp"
#include "borrow_origin.hpp"
#include "def/def.hpp"
#include "lower/expr/adt.hpp"

namespace mosaic::own {

namespace {

bool loan_conflicts(bool exclusive, Access access) {
    if (exclusive) {
        return true;
    }
    return access == Access::MutBorrow || access == Access::Write || access == Access::Move ||
        access == Access::Drop || access == Access::ScopeEnd;
}

bool has_deref(const mir::Body& body, const mir::Place& place) {
    for (const mir::Projection& projection : body.projections_of(place)) {
        if (projection.kind == mir::ProjectionKind::Deref) {
            return true;
        }
    }
    return false;
}

}

void Analyzer::check_available(const Resolved& resolved, const mir::Place& place, bool deep) {
    const PathNode& node = facts_.paths[resolved.path];
    if (!node.tracked) {
        return;
    }

    const std::uint8_t states = deep ? subtree_states(resolved.path) : state_.paths[resolved.path];
    if (states == place_state::available) {
        return;
    }

    const std::string name = describe(place);
    const bool some_available = (states & place_state::available) != 0;
    const bool gone = (states & (place_state::moved | place_state::consumed)) != 0;

    if (!gone) {
        error(code::uninit_use, span_, "use of " + name + " before it is initialized");
        return;
    }

    const bool partial = state_.paths[resolved.path] == place_state::available;
    if (partial) {
        error(code::move_use, span_, "use of " + name + " which is partially moved");
    } else if (some_available) {
        error(code::move_use, span_, "use of " + name + " which may have been moved");
    } else {
        error(code::move_use, span_, "use of moved value " + name);
    }
    explain_moved(resolved.path);
}

void Analyzer::check_parents(std::uint32_t path, const mir::Place& place) {
    for (std::uint32_t parent = facts_.paths[path].parent; parent != none;
         parent = facts_.paths[parent].parent) {
        if (!facts_.paths[parent].tracked || state_.paths[parent] == place_state::available) {
            continue;
        }

        error(
            code::move_use,
            span_,
            "assignment to " + describe(place) + " whose parent is not fully initialized"
        );
        explain_moved(parent);
        return;
    }
}

void Analyzer::check_partial_move(std::uint32_t path, const mir::Place& place) {
    if ((state_.paths[path] & place_state::available) == 0) {
        return;
    }

    for (std::uint32_t parent = facts_.paths[path].parent; parent != none;
         parent = facts_.paths[parent].parent) {
        const PathNode& node = facts_.paths[parent];
        if (!prohibits_partial_move(node.type)) {
            continue;
        }

        error(
            code::move_partial,
            span_,
            "cannot move " + describe(place) + " out of " + describe_path(parent) +
                " because it has drop glue or is linear; move the whole value or replace the field"
        );
        return;
    }
}

void Analyzer::record_illegal_moves() {
    flagged_moves_.assign(facts_.paths.size(), 0);

    const auto mark = [&](const mir::Place& place) {
        const Resolved resolved = resolve(place);
        if (resolved.indirect) {
            return;
        }

        for (std::uint32_t parent = facts_.paths[resolved.path].parent; parent != none;
             parent = facts_.paths[parent].parent) {
            if (!prohibits_partial_move(facts_.paths[parent].type)) {
                continue;
            }

            for (std::uint32_t i = resolved.path; i < facts_.paths[resolved.path].end; ++i) {
                flagged_moves_[i] = 1;
            }
            return;
        }
    };

    for (const mir::BasicBlock& block : body_->blocks) {
        for (const mir::Statement& statement : body_->statements_of(block)) {
            const auto* assign = std::get_if<mir::Assign>(&statement.data);
            if (assign == nullptr) {
                continue;
            }

            each_rvalue_operand(*body_, assign->value, [&](const mir::Operand& operand) {
                if (operand.kind == mir::OperandKind::Move) {
                    mark(operand.place);
                }
            });
        }

        each_terminator_operand(*body_, block.terminator, [&](const mir::Operand& operand) {
            if (operand.kind == mir::OperandKind::Move) {
                mark(operand.place);
            }
        });
    }
}

bool Analyzer::overlaps(const Loan& loan, const mir::Place& place) const {
    if (loan.place.local != place.local) {
        return false;
    }

    const std::span<const mir::Projection> lhs = body_->projections_of(loan.place);
    const std::span<const mir::Projection> rhs = body_->projections_of(place);
    const std::size_t shared = lhs.size() < rhs.size() ? lhs.size() : rhs.size();

    for (std::size_t i = 0; i < shared; ++i) {
        const bool same_kind = lhs[i].kind == rhs[i].kind;
        if (same_kind && lhs[i].kind == mir::ProjectionKind::Field &&
            lhs[i].value != rhs[i].value) {
            return false;
        }
    }
    return true;
}

void Analyzer::collect_live_loans() {
    const std::size_t words = facts_.loan_words;
    bit_zero(live_loans_.data(), words);
    bit_zero(live_weak_.data(), words);
    live_ready_ = true;

    bit_each(after_, holder_words_, [&](std::uint32_t holder) {
        const mir::LocalId local = facts_.holders[holder];
        if (local.value == exclude_) {
            return;
        }

        const std::uint64_t* held = state_.loans.data() + (holder * words);
        static_cast<void>(bit_merge(live_loans_.data(), held, words));
        if (weak_[local.value] == 0) {
            static_cast<void>(bit_merge(live_weak_.data(), held, words));
        }
    });
}

std::uint32_t Analyzer::pinning_obligation(std::uint32_t loan) const {
    const std::size_t words = facts_.loan_words;
    std::uint32_t found = none;

    bit_each(after_, holder_words_, [&](std::uint32_t holder) {
        const std::uint32_t owner = captured_by_[facts_.holders[holder].value];
        const bool holds = bit_test(state_.loans.data() + (holder * words), loan);
        if (found == none && holds && owner != none &&
            (state_.obligations[owner] & obligation_state::pending) != 0) {
            found = owner;
        }
    });
    return found;
}

void Analyzer::check_conflict(const mir::Place& place, Access access, bool whole_assign) {
    if (loans_.empty()) {
        return;
    }

    if (!live_ready_) {
        collect_live_loans();
    }

    const bool pins = access == Access::Move || access == Access::Write || access == Access::Drop ||
        access == Access::ScopeEnd;
    const std::uint64_t* live = pins ? live_loans_.data() : live_weak_.data();

    std::uint32_t conflict = none;
    bit_each(live, facts_.loan_words, [&](std::uint32_t id) {
        if (conflict != none || is_param_loan(id, loans_.size())) {
            return;
        }
        const Loan& loan = loans_[id];
        if (!loan_conflicts(loan.exclusive, access)) {
            return;
        }
        if (access == Access::ScopeEnd && !owns_storage(loan.place)) {
            return;
        }

        const bool killed =
            whole_assign && loan.place.local == place.local && has_deref(*body_, loan.place);
        if (!killed && overlaps(loan, place)) {
            conflict = id;
        }
    });

    if (conflict == none) {
        return;
    }

    report_conflict(conflict, place, access);
}

void Analyzer::check_activation(const mir::Call& call) {
    if (loans_.empty()) {
        return;
    }

    const std::size_t words = facts_.loan_words;
    const auto args = body_->operands_of(call.args);
    for (const mir::Operand& arg : args) {
        if (arg.kind == mir::OperandKind::Constant) {
            continue;
        }

        const Access access = mir::is_move_operand(arg.kind) ? Access::Move : Access::Read;
        std::uint32_t conflict = none;
        for (const mir::Operand& other : args) {
            if (conflict != none || &other == &arg || other.kind == mir::OperandKind::Constant ||
                other.place.local == arg.place.local) {
                continue;
            }

            const std::uint32_t holder = facts_.holder_of[other.place.local.value];
            if (holder == none) {
                continue;
            }

            const bool reserved = reserved_[other.place.local.value] != 0;
            const std::uint64_t* held = state_.loans.data() + holder * words;
            bit_each(held, words, [&](std::uint32_t id) {
                if (conflict != none || is_param_loan(id, loans_.size())) {
                    return;
                }
                const Loan& loan = loans_[id];
                const bool exclusive = loan.exclusive && !reserved;
                if (loan_conflicts(exclusive, access) && overlaps(loan, arg.place)) {
                    conflict = id;
                }
            });
        }

        if (conflict != none) {
            report_conflict(conflict, arg.place, access);
        }
    }
    const auto used_by_call = [&](mir::LocalId local) {
        for (const mir::Operand& operand : body_->operands_of(call.args)) {
            if (operand.kind != mir::OperandKind::Constant && operand.place.local == local) {
                return true;
            }
        }
        return false;
    };

    for (const mir::Operand& operand : body_->operands_of(call.args)) {
        const std::uint32_t reserved = operand.place.local.value;
        if (operand.kind != mir::OperandKind::Move || reserved_[reserved] == 0) {
            continue;
        }

        bit_zero(live_loans_.data(), words);
        const std::uint32_t own_holder = facts_.holder_of[reserved];
        for (std::uint32_t slot = 0; slot < facts_.holders.size(); ++slot) {
            const mir::LocalId local = facts_.holders[slot];
            const bool live = bit_test(after_, slot) || used_by_call(local);
            if (slot != own_holder && live && local.value != exclude_ &&
                captured_by_[local.value] == none) {
                static_cast<void>(
                    bit_merge(live_loans_.data(), state_.loans.data() + (slot * words), words)
                );
            }
        }

        bit_each(state_.loans.data() + (own_holder * words), words, [&](std::uint32_t id) {
            if (is_param_loan(id, loans_.size())) {
                return;
            }
            bit_each(live_loans_.data(), words, [&](std::uint32_t other) {
                if (other == id || is_param_loan(other, loans_.size()) ||
                    !overlaps(loans_[other], loans_[id].place)) {
                    return;
                }

                const std::string kind = loans_[other].exclusive ? "mutable" : "shared";
                error(
                    code::borrow_conflict,
                    span_,
                    "cannot borrow " + describe(loans_[id].place) +
                        " as mutable because it is also borrowed as " + kind
                );
                explain_loan(other);
            });
        });
    }
    live_ready_ = false;
}

void Analyzer::report_conflict(std::uint32_t id, const mir::Place& place, Access access) {
    const Loan& loan = loans_[id];
    const std::string name = describe(place);
    const std::string kind = loan.exclusive ? "mutable" : "shared";

    if (access == Access::Move) {
        const std::uint32_t pinned = pinning_obligation(id);
        if (pinned != none) {
            report_pinned_move(pinned, place);
            return;
        }
    }

    switch (access) {
    case Access::Read:
        error(code::borrow_conflict, span_, "cannot use " + name + " while it is mutably borrowed");
        break;
    case Access::SharedBorrow:
        error(
            code::borrow_conflict,
            span_,
            "cannot borrow " + name + " as shared because it is also borrowed as mutable"
        );
        break;
    case Access::MutBorrow:
        error(
            code::borrow_conflict,
            span_,
            "cannot borrow " + name + " as mutable because it is also borrowed as " + kind
        );
        break;
    case Access::Write:
        error(code::borrow_conflict, span_, "cannot assign to " + name + " because it is borrowed");
        break;
    case Access::Move:
        error(
            code::borrow_conflict,
            span_,
            "cannot move out of " + name + " because it is borrowed"
        );
        break;
    case Access::Drop:
        error(code::borrow_conflict, span_, name + " is dropped while it is still borrowed");
        break;
    case Access::ScopeEnd:
        error(code::borrow_conflict, span_, name + " goes out of scope while it is still borrowed");
        break;
    }
    explain_loan(id);
}

void Analyzer::report_pinned_move(std::uint32_t obligation, const mir::Place& place) {
    const mir::Obligation& pinned = body_->obligations[obligation];
    const bool errdefer = pinned.kind == mir::ObligationKind::ErrDefer;

    if (errdefer) {
        error(
            code::pending_move,
            span_,
            "cannot move " + describe(place) + " because an error path still runs its errdefer"
        );
        note(pinned.span, "errdefer registered here, it runs again if a later step fails");
        return;
    }

    error(
        code::pending_move,
        span_,
        "cannot move " + describe(place) + " while a pending defer releases it"
    );
    note(pinned.span, "defer registered here");
    note(span_, "use `errdefer` so that moving the value discharges the cleanup");
}

void Analyzer::report_escape(std::uint32_t id) {
    const Loan& loan = loans_[id];

    error(
        code::borrow_escape,
        span_,
        "returns a reference to " + describe_local(loan.place.local) +
            ", which does not outlive the function"
    );
    note(body_->statements[mir::List<mir::Statement>{loan.statement, 1}][0].span, "borrowed here");
}

void Analyzer::error(std::string_view code, base::Span span, std::string message) {
    current_code_ = code;
    muted_ = false;

    for (const Reported& seen : reported_) {
        if (seen.code == code && seen.span == span) {
            muted_ = true;
            return;
        }
    }

    reported_.push_back(Reported{.code = code, .span = span});
    ++errors_;
    diagnostics_.error(code, file_, span, std::move(message));
}

void Analyzer::note(base::Span span, std::string message) {
    if (!muted_) {
        diagnostics_.note(current_code_, file_, span, std::move(message));
    }
}

std::string Analyzer::describe_local(mir::LocalId local) const {
    const mir::LocalDecl& decl = body_->local(local);
    if (!decl.has_name) {
        return "a temporary value";
    }
    return "`" + std::string(env_.interner.resolve(decl.name)) + "`";
}

std::string Analyzer::field_label(
    sema::TypeRef owner,
    bool in_variant,
    std::uint32_t variant,
    std::uint32_t index
) const {
    const sema::AdtInfo* info = mir::adt_info_of(env_.typed, body_->types, owner);
    if (info != nullptr) {
        const auto payloads = mir::payloads_of(env_.typed, *info, in_variant, variant);
        if (index < payloads.size()) {
            const base::Symbol symbol = payloads[index].name;
            const std::string_view name = env_.interner.resolve(symbol);
            if (symbol.value != 0 && !name.empty()) {
                return std::string(name);
            }
        }
    }
    return std::to_string(index);
}

std::string Analyzer::describe(const mir::Place& place) const {
    const mir::LocalDecl& decl = body_->local(place.local);
    std::string text = decl.has_name ? std::string(env_.interner.resolve(decl.name)) : "temporary";

    sema::TypeRef owner = decl.type;
    bool in_variant = false;
    std::uint32_t variant = 0;

    const auto projections = body_->projections_of(place);
    std::size_t first = 0;
    if (body_->kind == mir::BodyKind::Closure && place.local.value == 1 &&
        projections.size() >= 2 && projections[1].kind == mir::ProjectionKind::Field) {
        const sema::ClosureInfo& info = env_.typed.closures.info(body_->closure);
        const sema::Capture& capture = env_.typed.closures.captures_of(info)[projections[1].value];

        text = std::string(env_.interner.resolve(capture.name));
        first = std::min<std::size_t>(info.is_move ? 2 : 3, projections.size());
        owner = projections[first - 1].type;
    }

    for (std::size_t i = first; i < projections.size(); ++i) {
        const mir::Projection& projection = projections[i];
        if (projection.kind == mir::ProjectionKind::Field) {
            text += "." + field_label(owner, in_variant, variant, projection.value);
            in_variant = false;
        } else if (projection.kind == mir::ProjectionKind::Deref) {
            text.insert(0, "*");
        } else if (projection.kind == mir::ProjectionKind::Index) {
            text += "[..]";
        } else {
            in_variant = true;
            variant = projection.value;
            continue;
        }
        owner = projection.type;
    }
    return "`" + text + "`";
}

std::string Analyzer::describe_path(std::uint32_t path) const {
    std::string suffix;
    std::uint32_t current = path;

    while (facts_.paths[current].parent != none) {
        const PathNode& node = facts_.paths[current];
        std::uint32_t above = node.parent;
        bool in_variant = false;
        std::uint32_t variant = 0;

        if (facts_.paths[above].kind == mir::ProjectionKind::Downcast &&
            facts_.paths[above].parent != none) {
            in_variant = true;
            variant = facts_.paths[above].value;
            above = facts_.paths[above].parent;
        }

        if (node.kind == mir::ProjectionKind::Field) {
            std::string piece = ".";
            piece += field_label(facts_.paths[above].type, in_variant, variant, node.value);
            suffix.insert(0, piece);
        }
        current = node.parent;
    }

    const mir::LocalDecl& decl = body_->local(facts_.paths[current].local);
    std::string root = decl.has_name ? std::string(env_.interner.resolve(decl.name)) : "temporary";
    return "`" + root + suffix + "`";
}

}
