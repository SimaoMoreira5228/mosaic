#include <algorithm>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "validate/origin.hpp"
#include "validate/validator.hpp"

namespace mosaic::own {

void Validator::check_entry() {
    if (facts_.reachable[0] == 0) {
        fail("entry block is not marked reachable");
        return;
    }

    for (std::uint32_t local = 0; local < body_.locals.size(); ++local) {
        const bool given = body_.locals[local].kind == mir::LocalKind::Arg;
        const std::uint8_t initial = given ? place_state::available : place_state::uninitialized;
        const std::uint32_t root = facts_.root_of[local];

        for (std::uint32_t i = root; i < facts_.paths[root].end; ++i) {
            const bool claimed = (facts_.path_entry[i] & initial) == initial;
            if (facts_.paths[i].tracked && !claimed) {
                fail("entry state does not cover the initial state");
                return;
            }
        }
    }

    const std::uint32_t param_loans = validator_parameter_loan_count(body_);
    const std::uint32_t real_loans = static_cast<std::uint32_t>(facts_.loan_statement.size());
    for (std::uint32_t slot = 0; slot < holders_; ++slot) {
        const mir::LocalId local = facts_.holders[slot];
        for (std::uint32_t arg = 1; arg <= param_loans; ++arg) {
            const std::uint32_t id = validator_parameter_loan_id(real_loans, mir::LocalId{arg});
            const bool recorded = id / 64 < words_ &&
                ((facts_.loan_entry[slot * words_ + id / 64] >> (id % 64)) & std::uint64_t{1}) != 0;
            const bool expected = local.value == arg;
            if (recorded != expected) {
                fail(
                    expected ? "entry loan set does not record a parameter origin"
                             : "entry loan set records a foreign parameter origin"
                );
                return;
            }
        }
    }
}

void Validator::apply(const Touch& touch, std::uint32_t statement_id) {
    const mir::Place& place = *touch.place;
    bool indirect = false;
    const std::uint32_t path = path_of(place, indirect);
    const std::uint32_t slot = holder(place.local);

    if (slot != none && ((touch.operand && touch.result_source) || touch.borrow)) {
        for (std::size_t w = 0; w < words_; ++w) {
            incoming_[w] |= loan_state_[slot * words_ + w];
        }
    }

    if (touch.borrow) {
        const std::uint32_t loan = facts_.loan_of_statement[statement_id];
        if (loan == none) {
            fail("borrow has no loan in the annotation");
        } else {
            incoming_[loan / 64] |= std::uint64_t{1} << (loan % 64);
        }
    }

    const PathNode& node = facts_.paths[path];
    if (node.tracked) {
        const std::uint8_t seen = touch.deep ? union_of(path) : path_state_[path];
        if (seen != place_state::available) {
            fail("use of a place that is not available in the claimed state");
        }
    }

    check_conflict(place, touch.use, false);

    if (touch.use != Use::Move) {
        return;
    }

    if (indirect) {
        fail("move out of a borrowed place");
        return;
    }

    if (!touch.destructure) {
        for (std::uint32_t up = facts_.paths[path].parent; up != none;
             up = facts_.paths[up].parent) {
            const sema::TypeRef owner = facts_.paths[up].type;
            if (owns_linear(owner, 0) || owns_glue(owner, 0)) {
                fail("partial move out of a value with drop glue or linear fields");
                break;
            }
        }
    }

    for (std::uint32_t i = path; i < node.end; ++i) {
        if (facts_.paths[i].tracked) {
            path_state_[i] = place_state::moved;
        }
    }

    if (slot != none && place.projections.empty()) {
        for (std::size_t w = 0; w < words_; ++w) {
            loan_state_[slot * words_ + w] = 0;
        }
    }
}

void Validator::write(const mir::Place& place, bool whole, bool wide) {
    bool indirect = false;
    const std::uint32_t path = path_of(place, indirect);

    check_conflict(place, Use::Write, whole);

    if (indirect) {
        if (facts_.paths[path].tracked && path_state_[path] != place_state::available) {
            fail("write through a place that is not available");
        }
    } else {
        for (std::uint32_t up = facts_.paths[path].parent; up != none;
             up = facts_.paths[up].parent) {
            if (facts_.paths[up].tracked && path_state_[up] != place_state::available) {
                fail("write into a parent that is not fully initialized");
                break;
            }
        }

        for (std::uint32_t i = path; i < facts_.paths[path].end; ++i) {
            if (facts_.paths[i].tracked) {
                path_state_[i] = place_state::available;
            }
        }
    }

    const std::uint32_t slot = holder(place.local);
    if (slot == none) {
        return;
    }

    for (std::size_t w = 0; w < words_; ++w) {
        std::uint64_t& target = loan_state_[slot * words_ + w];
        target = wide ? (target | incoming_[w]) : incoming_[w];
    }
}

void Validator::drop(const mir::DropIfAvailable& dropped, std::uint32_t id) {
    const mir::Place& place = dropped.place;
    bool indirect = false;
    const std::uint32_t path = path_of(place, indirect);
    if (indirect) {
        return;
    }

    const std::uint8_t seen = union_of(path);
    const bool live = (seen & place_state::available) != 0;

    DropMode expected = DropMode::Never;
    if (seen == place_state::available) {
        expected = DropMode::Always;
    } else if (live) {
        expected = DropMode::Dynamic;
    }

    if (facts_.drops[id] != expected) {
        fail("drop resolution does not match the claimed state");
    }
    if (live || !place.projections.empty()) {
        check_glue_precondition(dropped, path, expected);
    }
    if (!live) {
        return;
    }

    check_conflict(place, Use::Drop, false);

    for (std::uint32_t i = path; i < facts_.paths[path].end; ++i) {
        if (!facts_.paths[i].tracked) {
            continue;
        }

        if (!dropped.run_glue) {
            path_state_[i] = place_state::consumed;
        } else if ((path_state_[i] & place_state::available) != 0) {
            path_state_[i] = static_cast<std::uint8_t>(
                (path_state_[i] & ~place_state::available) | place_state::consumed
            );
        }
    }
}

void Validator::check_glue_precondition(
    const mir::DropIfAvailable& dropped,
    std::uint32_t path,
    DropMode mode
) {
    if (!dropped.place.projections.empty()) {
        if (mode != DropMode::Always) {
            fail("a field drop runs while the field may be moved out");
        }
        return;
    }

    if (!dropped.run_glue || (path_state_[path] & place_state::available) == 0 ||
        (path_state_[path] & place_state::moved) != 0) {
        return;
    }

    for (std::uint32_t i = path + 1; i < facts_.paths[path].end; ++i) {
        if (facts_.paths[i].tracked && (path_state_[i] & place_state::moved) != 0) {
            fail("glue runs on a value with a field moved out");
            return;
        }
    }
}

bool Validator::owns_glue(sema::TypeRef type, int depth) const {
    if (depth > 8 || owns_linear(type, 0)) {
        return false;
    }

    const sema::TypeTable& types = body_.types;
    if (types.kind(type) == sema::TypeKind::Array) {
        return owns_glue(types.element(type), depth + 1);
    }
    if (types.kind(type) != sema::TypeKind::Adt) {
        return false;
    }

    const sema::DefId def = types.adt_def(type);
    if (typed_.prelude.is_structural_wrapper(def)) {
        return std::ranges::any_of(types.args(type), [&](sema::TypeRef arg) {
            return owns_glue(arg, depth + 1);
        });
    }

    return declares_glue(def, depth);
}

bool Validator::has_user_drop(sema::DefId def) const {
    const auto name = env_.interner.find("drop");
    if (!name) {
        return false;
    }

    const sema::DefId member = env_.package.members.find(def, *name);
    return member.valid() && env_.package.defs[member].kind == sema::DefKind::Method;
}

bool Validator::declares_glue(sema::DefId def, int depth) const {
    if (has_user_drop(def)) {
        return true;
    }

    const sema::AdtInfo* info = typed_.adts.find(def);
    if (info == nullptr || info->is_union || info->param_count != 0) {
        return false;
    }

    const auto any_glue = [&](std::span<const sema::Payload> payloads) {
        return std::ranges::any_of(payloads, [&](const sema::Payload& payload) {
            return owns_glue(payload.type, depth + 1);
        });
    };

    if (!info->is_enum) {
        return any_glue(typed_.adts.fields(*info));
    }

    return std::ranges::any_of(
        typed_.adts.variants_of(*info),
        [&](const sema::VariantInfo& variant) {
            return any_glue(typed_.adts.payload(variant));
        }
    );
}

void Validator::check_leaks() {
    for (std::uint32_t local = 1; local < body_.locals.size(); ++local) {
        const std::uint32_t root = facts_.root_of[local];
        const bool owned = root != none && facts_.paths[root].tracked &&
            (path_state_[root] & place_state::available) != 0;

        if (owned && owns_glue(body_.locals[local].type, 0)) {
            fail("a value that needs drop is still owned at return");
        }
        if (owned && owns_linear(body_.locals[local].type, 0)) {
            fail("a linear value is still available at return");
        }
    }
}

void Validator::step(const mir::Statement& statement, std::uint32_t id) {
    exclude_ = none;

    if (const auto* assign = std::get_if<mir::Assign>(&statement.data)) {
        const bool whole = assign->dest.projections.empty();

        std::ranges::fill(incoming_, 0);
        exclude_ = whole ? assign->dest.local.value : none;

        touches(assign->value, touched_);
        const std::vector<Touch> pending = touched_;
        for (const Touch& touch : pending) {
            apply(touch, id);
        }
        write(assign->dest, whole, !whole);
    } else if (const auto* event = std::get_if<mir::ObligationEvent>(&statement.data)) {
        const bool registers = event->action == mir::ObligationAction::Register;
        obligation_state_[event->id.value] =
            registers ? obligation_state::pending : obligation_state::idle;
    } else if (const auto* dropped = std::get_if<mir::DropIfAvailable>(&statement.data)) {
        drop(*dropped, id);
    } else if (const auto* required = std::get_if<mir::RequireConsumed>(&statement.data)) {
        require_consumed(*required);
    } else if (const auto* marked = std::get_if<mir::MarkConsumed>(&statement.data)) {
        mark_consumed(*marked);
    } else if (const auto* dead = std::get_if<mir::StorageDead>(&statement.data)) {
        check_conflict(dead->place, Use::ScopeEnd, false);
    }
}

void Validator::check_return() {
    check_leaks();
    check_stored_loans_outlive();

    const std::uint32_t slot = holder(mir::Body::return_local);
    if (slot == none) {
        return;
    }

    for (std::uint32_t id = 0; id < facts_.loan_statement.size(); ++id) {
        if (((loan_state_[slot * words_ + id / 64] >> (id % 64)) & 1U) == 0) {
            continue;
        }

        const mir::Place* borrowed = nullptr;
        bool exclusive = false;
        if (loan_of(id, borrowed, exclusive) && owns(*borrowed)) {
            fail("returned reference points into the callee frame");
        }
    }

    const ValidatorReturnOrigin origin = validator_return_origin(body_, env_);
    if (!origin.constrained) {
        return;
    }

    const std::uint32_t real_loans = static_cast<std::uint32_t>(facts_.loan_statement.size());
    const std::uint32_t param_loans = validator_parameter_loan_count(body_);
    for (std::uint32_t arg = 1; arg <= param_loans; ++arg) {
        if (arg == origin.designated.value || holder(mir::LocalId{arg}) == none) {
            continue;
        }
        const std::uint32_t id = validator_parameter_loan_id(real_loans, mir::LocalId{arg});
        if (((loan_state_[slot * words_ + id / 64] >> (id % 64)) & 1U) != 0) {
            fail("returned view carries a non-designated parameter's borrow");
            return;
        }
    }
}

void Validator::check_edge(std::uint32_t target) {
    if (facts_.reachable[target] == 0) {
        fail("successor is not marked reachable");
        return;
    }

    for (std::size_t i = 0; i < paths_; ++i) {
        if ((path_state_[i] & ~facts_.path_entry[target * paths_ + i]) != 0) {
            fail("edge is not covered by the successor path states");
            return;
        }
    }

    for (std::size_t i = 0; i < obligations_; ++i) {
        if ((obligation_state_[i] & ~facts_.obligation_entry[target * obligations_ + i]) != 0) {
            fail("edge is not covered by the successor obligation states");
            return;
        }
    }

    const std::size_t count = holders_ * words_;
    for (std::size_t i = 0; i < count; ++i) {
        if ((loan_state_[i] & ~facts_.loan_entry[target * count + i]) != 0) {
            fail("edge is not covered by the successor loan sets");
            return;
        }
    }
}

void Validator::step_terminator(const mir::Terminator& terminator) {
    std::ranges::fill(incoming_, 0);
    exclude_ = none;

    const mir::Place* dest = nullptr;
    if (const auto* call = std::get_if<mir::Call>(&terminator.data)) {
        dest = &call->dest;
    } else if (const auto* checked = std::get_if<mir::Checked>(&terminator.data)) {
        dest = &checked->dest;
    }
    if (dest != nullptr && dest->projections.empty()) {
        exclude_ = dest->local.value;
    }

    if (const auto* call = std::get_if<mir::Call>(&terminator.data)) {
        check_activation(*call);
        stage_stores(*call);
    }

    touches(terminator, touched_);
    if (const auto* call = std::get_if<mir::Call>(&terminator.data)) {
        const ValidatorCallOrigin origins = validator_call_origin(body_, env_, *call);
        const auto args = body_.operands_of(call->args);
        for (Touch& touch : touched_) {
            if (!touch.operand) {
                continue;
            }
            if (call->callee.kind == mir::CalleeKind::Indirect &&
                touch.place == &call->callee.value.place) {
                touch.result_source = origins.callee;
                continue;
            }
            for (std::uint32_t i = 0; i < args.size(); ++i) {
                if (touch.place == &args[i].place) {
                    touch.result_source = origins.includes_argument(i);
                    break;
                }
            }
        }
    }
    const std::vector<Touch> pending = touched_;
    for (const Touch& touch : pending) {
        apply(touch, 0);
    }

    if (dest != nullptr && std::holds_alternative<mir::Call>(terminator.data)) {
        release_non_owning_loans(std::get<mir::Call>(terminator.data), *dest);
    }
    if (dest != nullptr) {
        write(*dest, dest->projections.empty(), !dest->projections.empty());
    }
    commit_stores();
    if (std::holds_alternative<mir::Return>(terminator.data)) {
        check_return();
    }
}

void Validator::replay(std::uint32_t id) {
    const mir::BasicBlock& block = body_.blocks[id];
    const auto statements = body_.statements_of(block);
    const auto loans = static_cast<std::ptrdiff_t>(holders_ * words_);
    const auto at = static_cast<std::ptrdiff_t>(id);

    block_ = id;
    index_ = 0;
    path_state_.assign(
        facts_.path_entry.begin() + at * static_cast<std::ptrdiff_t>(paths_),
        facts_.path_entry.begin() + (at + 1) * static_cast<std::ptrdiff_t>(paths_)
    );
    obligation_state_.assign(
        facts_.obligation_entry.begin() + at * static_cast<std::ptrdiff_t>(obligations_),
        facts_.obligation_entry.begin() + (at + 1) * static_cast<std::ptrdiff_t>(obligations_)
    );
    loan_state_.assign(
        facts_.loan_entry.begin() + at * loans,
        facts_.loan_entry.begin() + (at + 1) * loans
    );

    constexpr std::uint8_t both = obligation_state::idle | obligation_state::pending;
    const bool aborts = std::holds_alternative<mir::Trap>(block.terminator.data) ||
        std::holds_alternative<mir::Unreachable>(block.terminator.data);
    for (const std::uint8_t state : obligation_state_) {
        if (state == both && !aborts) {
            fail("obligation states disagree at a join");
        }
    }

    block_liveness(id);
    for (std::uint32_t i = 0; i < statements.size(); ++i) {
        index_ = i;
        after_ = live_after_.data() + static_cast<std::ptrdiff_t>(i * holder_words_);
        step(statements[i], block.statements.start + i);
    }

    index_ = static_cast<std::uint32_t>(statements.size());
    after_ = live_after_.data() + static_cast<std::ptrdiff_t>(statements.size() * holder_words_);
    step_terminator(block.terminator);

    successors(block.terminator);
    const std::vector<std::uint32_t> targets = succ_;
    for (const std::uint32_t target : targets) {
        check_edge(target);
    }
}

void Validator::check_activation(const mir::Call& call) {
    if (facts_.loan_statement.empty()) {
        return;
    }

    const auto args = body_.operands_of(call.args);
    for (const mir::Operand& arg : args) {
        if (arg.kind == mir::OperandKind::Constant) {
            continue;
        }

        const Use use = mir::is_move_operand(arg.kind) ? Use::Move : Use::Read;
        for (const mir::Operand& other : args) {
            if (&other == &arg || other.kind == mir::OperandKind::Constant ||
                other.place.local == arg.place.local) {
                continue;
            }

            const std::uint32_t slot = holder(other.place.local);
            if (slot == none) {
                continue;
            }

            const bool reserved = reserved_[other.place.local.value] != 0;
            for (std::uint32_t id = 0; id < facts_.loan_statement.size(); ++id) {
                const bool held = ((loan_state_[slot * words_ + id / 64] >> (id % 64)) & 1U) != 0;
                if (!held) {
                    continue;
                }

                const mir::Place* borrowed = nullptr;
                bool exclusive = false;
                if (loan_of(id, borrowed, exclusive) &&
                    conflicts(*borrowed, exclusive && !reserved, arg.place, use, false)) {
                    fail("call argument conflicts with another argument's borrow");
                    return;
                }
            }
        }
    }

    for (const mir::Operand& operand : args) {
        const std::uint32_t reserved = operand.place.local.value;
        if (operand.kind != mir::OperandKind::Move || reserved_[reserved] == 0) {
            continue;
        }

        const std::uint32_t own_slot = holder(operand.place.local);
        std::vector<std::uint64_t> others(words_, 0);
        for (std::uint32_t slot = 0; slot < holders_; ++slot) {
            const mir::LocalId local = facts_.holders[slot];
            const bool passed = std::ranges::any_of(args, [&](const mir::Operand& arg) {
                return arg.kind != mir::OperandKind::Constant && arg.place.local == local;
            });
            const bool alive = ((after_[slot / 64] >> (slot % 64)) & 1U) != 0 || passed;
            if (slot == own_slot || !alive || local.value == exclude_ ||
                captured_[local.value] != 0) {
                continue;
            }
            for (std::size_t w = 0; w < words_; ++w) {
                others[w] |= loan_state_[slot * words_ + w];
            }
        }

        for (std::uint32_t id = 0; id < facts_.loan_statement.size(); ++id) {
            const mir::Place* mine = nullptr;
            bool exclusive = false;
            const bool held = ((loan_state_[own_slot * words_ + id / 64] >> (id % 64)) & 1U) != 0;
            if (!held || !loan_of(id, mine, exclusive)) {
                continue;
            }

            for (std::uint32_t other = 0; other < facts_.loan_statement.size(); ++other) {
                const mir::Place* theirs = nullptr;
                bool their_exclusive = false;
                const bool live = ((others[other / 64] >> (other % 64)) & 1U) != 0;
                if (live && other != id && loan_of(other, theirs, their_exclusive) &&
                    conflicts(*theirs, their_exclusive, *mine, Use::MutBorrow, false)) {
                    fail("call activates a borrow that overlaps another live borrow");
                }
            }
        }
    }
}
}
