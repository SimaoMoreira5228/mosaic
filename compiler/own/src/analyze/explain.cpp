#include <variant>

#include "analyze/analyzer.hpp"
#include "analyze/bits.hpp"
#include "analyze/walk.hpp"
#include "ir/successors.hpp"

namespace mosaic::own {

namespace {

bool mentions(const mir::Body& body, const mir::Place& place, mir::LocalId local) {
    if (place.local == local) {
        return true;
    }

    for (const mir::Projection& projection : body.projections_of(place)) {
        if (projection.kind == mir::ProjectionKind::Index && projection.value == local.value) {
            return true;
        }
    }
    return false;
}

}

bool Analyzer::paths_overlap(std::uint32_t lhs, std::uint32_t rhs) const {
    const bool inside = lhs <= rhs && rhs < facts_.paths[lhs].end;
    const bool outside = rhs <= lhs && lhs < facts_.paths[rhs].end;
    return inside || outside;
}

bool Analyzer::statement_moves(const mir::Statement& statement, std::uint32_t path) const {
    const auto* assign = std::get_if<mir::Assign>(&statement.data);
    if (assign == nullptr) {
        return false;
    }

    bool found = false;
    each_rvalue_operand(*body_, assign->value, [&](const mir::Operand& operand) {
        if (operand.kind != mir::OperandKind::Move) {
            return;
        }

        const Resolved resolved = resolve(operand.place);
        found = found || (!resolved.indirect && paths_overlap(resolved.path, path));
    });
    return found;
}

bool Analyzer::terminator_moves(const mir::Terminator& terminator, std::uint32_t path) const {
    bool found = false;
    each_terminator_operand(*body_, terminator, [&](const mir::Operand& operand) {
        if (operand.kind != mir::OperandKind::Move) {
            return;
        }

        const Resolved resolved = resolve(operand.place);
        found = found || (!resolved.indirect && paths_overlap(resolved.path, path));
    });
    return found;
}

bool Analyzer::statement_reinits(const mir::Statement& statement, std::uint32_t path) const {
    const auto* assign = std::get_if<mir::Assign>(&statement.data);
    if (assign == nullptr) {
        return false;
    }

    const Resolved resolved = resolve(assign->dest);
    return !resolved.indirect && resolved.path <= path && path < facts_.paths[resolved.path].end;
}

bool Analyzer::statement_uses(const mir::Statement& statement, mir::LocalId local) const {
    const auto* assign = std::get_if<mir::Assign>(&statement.data);
    if (assign == nullptr) {
        return false;
    }

    bool found = !assign->dest.projections.empty() && mentions(*body_, assign->dest, local);
    each_rvalue_place(*body_, assign->value, [&](const mir::Place& place) {
        found = found || mentions(*body_, place, local);
    });
    return found;
}

bool Analyzer::terminator_uses(const mir::Terminator& terminator, mir::LocalId local) const {
    bool found = false;
    each_terminator_place(*body_, terminator, [&](const mir::Place& place) {
        found = found || mentions(*body_, place, local);
    });

    if (std::holds_alternative<mir::Return>(terminator.data)) {
        found = found || local == mir::Body::return_local;
    }
    return found;
}

void Analyzer::build_predecessors() {
    const std::size_t blocks = body_->blocks.size();

    pred_start_.assign(blocks + 1, 0);
    for (const mir::BasicBlock& block : body_->blocks) {
        mir::for_each_successor(*body_, block.terminator, [&](mir::BlockId target) {
            ++pred_start_[target.value + 1];
        });
    }

    for (std::size_t i = 0; i < blocks; ++i) {
        pred_start_[i + 1] += pred_start_[i];
    }

    pred_list_.assign(pred_start_[blocks], 0);
    std::vector<std::uint32_t> fill(pred_start_.begin(), pred_start_.end() - 1);
    for (std::uint32_t b = 0; b < blocks; ++b) {
        mir::for_each_successor(*body_, body_->blocks[b].terminator, [&](mir::BlockId target) {
            pred_list_[fill[target.value]++] = b;
        });
    }
}

std::optional<base::Span> Analyzer::find_move_origin(std::uint32_t path) {
    build_predecessors();

    const std::size_t blocks = body_->blocks.size();
    std::vector<std::uint8_t> seen(blocks, 0);
    std::vector<std::uint32_t> stack;
    base::Span found;

    const auto scan = [&](std::uint32_t id, std::size_t count, bool with_terminator) {
        const mir::BasicBlock& block = body_->blocks[id];
        if (with_terminator && terminator_moves(block.terminator, path)) {
            found = block.terminator.span;
            return 1;
        }

        const std::span<const mir::Statement> statements = body_->statements_of(block);
        for (std::size_t i = count; i > 0; --i) {
            if (statement_moves(statements[i - 1], path)) {
                found = statements[i - 1].span;
                return 1;
            }
            if (statement_reinits(statements[i - 1], path)) {
                return 2;
            }
        }
        return 0;
    };

    const auto enqueue = [&](std::uint32_t id) {
        for (std::uint32_t i = pred_start_[id]; i < pred_start_[id + 1]; ++i) {
            if (seen[pred_list_[i]] == 0) {
                seen[pred_list_[i]] = 1;
                stack.push_back(pred_list_[i]);
            }
        }
    };

    const std::size_t before =
        std::min<std::size_t>(index_, body_->statements_of(body_->blocks[block_]).size());
    const int first = scan(block_, before, false);
    if (first == 1) {
        return found;
    }
    if (first == 0) {
        enqueue(block_);
    }

    while (!stack.empty()) {
        const std::uint32_t id = stack.back();
        stack.pop_back();

        const std::size_t count = body_->statements_of(body_->blocks[id]).size();
        const int result = scan(id, count, true);
        if (result == 1) {
            return found;
        }
        if (result == 0) {
            enqueue(id);
        }
    }
    return std::nullopt;
}

std::optional<base::Span> Analyzer::find_next_use(mir::LocalId local) {
    const std::size_t blocks = body_->blocks.size();
    std::vector<std::uint8_t> seen(blocks, 0);
    std::vector<std::uint32_t> stack;
    base::Span found;

    const auto scan = [&](std::uint32_t id, std::size_t from) {
        const mir::BasicBlock& block = body_->blocks[id];
        const std::span<const mir::Statement> statements = body_->statements_of(block);

        for (std::size_t i = from; i < statements.size(); ++i) {
            if (statement_uses(statements[i], local)) {
                found = statements[i].span;
                return true;
            }
        }

        if (terminator_uses(block.terminator, local)) {
            found = block.terminator.span;
            return true;
        }

        mir::for_each_successor(*body_, block.terminator, [&](mir::BlockId target) {
            if (seen[target.value] == 0) {
                seen[target.value] = 1;
                stack.push_back(target.value);
            }
        });
        return false;
    };

    if (scan(block_, index_ + 1)) {
        return found;
    }

    while (!stack.empty()) {
        const std::uint32_t id = stack.back();
        stack.pop_back();
        if (scan(id, 0)) {
            return found;
        }
    }
    return std::nullopt;
}

void Analyzer::explain_moved(std::uint32_t path) {
    const std::optional<base::Span> origin = find_move_origin(path);
    if (origin) {
        note(*origin, "value moved here");
    }
}

void Analyzer::explain_loan(std::uint32_t id) {
    const Loan& loan = loans_[id];
    const mir::Statement& origin =
        body_->statements[mir::List<mir::Statement>{.start = loan.statement, .count = 1}][0];
    note(origin.span, std::string(loan.exclusive ? "mutable" : "shared") + " borrow created here");

    const std::size_t words = facts_.loan_words;
    std::optional<base::Span> later;

    bit_each(after_, holder_words_, [&](std::uint32_t holder) {
        const mir::LocalId local = facts_.holders[holder];
        if (later || local.value == exclude_ ||
            !bit_test(state_.loans.data() + (holder * words), id)) {
            return;
        }
        later = find_next_use(local);
    });

    if (later) {
        note(*later, "the borrow is used again here");
    }
}

}
