#include <algorithm>
#include <string>
#include <variant>
#include <vector>

#include "validate/validator.hpp"

namespace mosaic::own {

void Validator::touches(const mir::Rvalue& value, std::vector<Touch>& out) const {
    out.clear();

    const auto operand = [&](const mir::Operand& item) {
        if (item.kind == mir::OperandKind::Constant) {
            return;
        }
        out.push_back(
            Touch{
                .place = &item.place,
                .use = mir::is_move_operand(item.kind) ? Use::Move : Use::Read,
                .operand = true,
                .destructure = item.kind == mir::OperandKind::Destructure,
            }
        );
    };

    if (const auto* use = std::get_if<mir::Use>(&value)) {
        operand(use->operand);
    } else if (const auto* binary = std::get_if<mir::Binary>(&value)) {
        operand(binary->lhs);
        operand(binary->rhs);
    } else if (const auto* unary = std::get_if<mir::Unary>(&value)) {
        operand(unary->operand);
    } else if (const auto* cast = std::get_if<mir::Cast>(&value)) {
        operand(cast->operand);
    } else if (const auto* aggregate = std::get_if<mir::Aggregate>(&value)) {
        for (const mir::Operand& item : body_.operands_of(aggregate->operands)) {
            operand(item);
        }
    } else if (const auto* repeat = std::get_if<mir::ArrayRepeat>(&value)) {
        operand(repeat->value);
    } else if (const auto* borrow = std::get_if<mir::Borrow>(&value)) {
        const bool raw = borrow->kind == mir::BorrowKind::Raw;
        const Use kind = borrow->kind == mir::BorrowKind::Mut ? Use::MutBorrow : Use::SharedBorrow;
        out.push_back(
            Touch{.place = &borrow->place, .use = raw ? Use::Read : kind, .borrow = !raw}
        );
    } else if (const auto* discriminant = std::get_if<mir::Discriminant>(&value)) {
        out.push_back(Touch{.place = &discriminant->place, .deep = false});
    } else if (const auto* len = std::get_if<mir::Len>(&value)) {
        out.push_back(Touch{.place = &len->place, .deep = false});
    } else if (const auto* handler = std::get_if<mir::SetTrapHandler>(&value)) {
        operand(handler->handler);
    } else if (const auto* parts = std::get_if<mir::ViewParts>(&value)) {
        operand(parts->pointer);
        operand(parts->length);
    } else if (const auto* c_string = std::get_if<mir::CStringRaw>(&value)) {
        operand(c_string->operand);
    } else if (const auto* memory = std::get_if<mir::RawMemory>(&value)) {
        operand(memory->pointer);
        if (memory->op != mir::RawMemoryOp::Read) {
            operand(memory->value);
        }
        if (memory->op == mir::RawMemoryOp::Copy) {
            operand(memory->count);
        }
    } else if (const auto* atomic = std::get_if<mir::Atomic>(&value)) {
        operand(atomic->pointer);
        if (atomic->op == mir::AtomicOp::CompareExchange) {
            operand(atomic->expected);
        }
        if (atomic->op != mir::AtomicOp::Load) {
            operand(atomic->value);
        }
    } else if (const auto* thread = std::get_if<mir::Thread>(&value)) {
        if (thread->op == mir::ThreadOp::Spawn) {
            operand(thread->entry);
        } else {
            operand(thread->handle);
        }
    } else if (const auto* channel = std::get_if<mir::Channel>(&value)) {
        switch (channel->op) {
        case mir::ChannelOp::Create:
            operand(channel->buffer);
            operand(channel->capacity);
            operand(channel->allocator);
            operand(channel->release);
            break;
        case mir::ChannelOp::Send:
            operand(channel->handle);
            operand(channel->value);
            break;
        case mir::ChannelOp::Recv:
        case mir::ChannelOp::CloseSender:
        case mir::ChannelOp::CloseReceiver:
        case mir::ChannelOp::CloneSender:
            operand(channel->handle);
            break;
        }
    } else if (const auto* slice = std::get_if<mir::Subslice>(&value)) {
        operand(slice->lower);
        operand(slice->upper);
        if (views(slice->place)) {
            out.push_back(Touch{.place = &slice->place, .operand = true});
            return;
        }
        out.push_back(
            Touch{
                .place = &slice->place,
                .use = slice->is_mut ? Use::MutBorrow : Use::SharedBorrow,
                .borrow = true,
            }
        );
    }
}

void Validator::touches(const mir::Terminator& terminator, std::vector<Touch>& out) const {
    out.clear();

    const auto operand = [&](const mir::Operand& item, bool result_source = true) {
        if (item.kind == mir::OperandKind::Constant) {
            return;
        }
        out.push_back(
            Touch{
                .place = &item.place,
                .use = mir::is_move_operand(item.kind) ? Use::Move : Use::Read,
                .operand = true,
                .result_source = result_source,
                .destructure = item.kind == mir::OperandKind::Destructure,
            }
        );
    };

    if (const auto* branch = std::get_if<mir::Branch>(&terminator.data)) {
        operand(branch->condition);
    } else if (const auto* select = std::get_if<mir::Switch>(&terminator.data)) {
        operand(select->discriminant);
    } else if (const auto* call = std::get_if<mir::Call>(&terminator.data)) {
        if (call->callee.kind == mir::CalleeKind::Indirect) {
            operand(call->callee.value, false);
        }
        for (const mir::Operand& item : body_.operands_of(call->args)) {
            operand(item, false);
        }
    } else if (const auto* checked = std::get_if<mir::Checked>(&terminator.data)) {
        operand(checked->lhs);
        operand(checked->rhs);
    }
}

void Validator::mark_live(const mir::Place& place, std::vector<std::uint64_t>& live) const {
    const auto set = [&](mir::LocalId local) {
        const std::uint32_t slot = holder(local);
        if (slot != none) {
            live[slot / 64] |= std::uint64_t{1} << (slot % 64);
        }
    };

    set(place.local);
    for (const mir::Projection& projection : body_.projections_of(place)) {
        if (projection.kind == mir::ProjectionKind::Index) {
            set(mir::LocalId{projection.value});
        }
    }
}

void Validator::kill(const mir::Place& place, std::vector<std::uint64_t>& live) const {
    if (!place.projections.empty()) {
        mark_live(place, live);
        return;
    }

    const std::uint32_t slot = holder(place.local);
    if (slot != none) {
        live[slot / 64] &= ~(std::uint64_t{1} << (slot % 64));
    }
}

void Validator::live_before(const mir::Statement& statement, std::vector<std::uint64_t>& live) {
    const auto* assign = std::get_if<mir::Assign>(&statement.data);
    if (assign == nullptr) {
        return;
    }

    kill(assign->dest, live);
    touches(assign->value, live_touched_);
    for (const Touch& touch : live_touched_) {
        mark_live(*touch.place, live);
    }
}

void Validator::live_before(const mir::Terminator& terminator, std::vector<std::uint64_t>& live) {
    if (const auto* call = std::get_if<mir::Call>(&terminator.data)) {
        kill(call->dest, live);
    } else if (const auto* checked = std::get_if<mir::Checked>(&terminator.data)) {
        kill(checked->dest, live);
    }

    if (std::holds_alternative<mir::Return>(terminator.data)) {
        mark_live(mir::Place{.local = mir::Body::return_local, .projections = {}}, live);
    }

    touches(terminator, live_touched_);
    for (const Touch& touch : live_touched_) {
        mark_live(*touch.place, live);
    }
}

void Validator::successors(const mir::Terminator& terminator) {
    succ_.clear();

    const auto add = [&](mir::BlockId target) {
        if (target.valid()) {
            succ_.push_back(target.value);
        }
    };

    if (const auto* jump = std::get_if<mir::Goto>(&terminator.data)) {
        add(jump->target);
    } else if (const auto* branch = std::get_if<mir::Branch>(&terminator.data)) {
        add(branch->then_block);
        add(branch->else_block);
    } else if (const auto* select = std::get_if<mir::Switch>(&terminator.data)) {
        for (const mir::SwitchCase& arm : body_.cases[select->cases]) {
            add(arm.target);
        }
        add(select->otherwise);
    } else if (const auto* call = std::get_if<mir::Call>(&terminator.data)) {
        add(call->target);
    } else if (const auto* checked = std::get_if<mir::Checked>(&terminator.data)) {
        add(checked->target);
        add(checked->trap);
    }
}

void Validator::liveness() {
    const std::size_t blocks = body_.blocks.size();

    live_in_.assign(blocks * holder_words_, 0);
    if (holder_words_ == 0) {
        return;
    }

    std::vector<std::uint64_t> live(holder_words_);
    bool changed = true;
    while (changed) {
        changed = false;

        for (std::size_t b = blocks; b > 0; --b) {
            const mir::BasicBlock& block = body_.blocks[b - 1];

            std::ranges::fill(live, 0);
            successors(block.terminator);
            for (const std::uint32_t target : succ_) {
                for (std::size_t w = 0; w < holder_words_; ++w) {
                    live[w] |= live_in_[target * holder_words_ + w];
                }
            }

            live_before(block.terminator, live);
            const auto statements = body_.statements_of(block);
            for (std::size_t i = statements.size(); i > 0; --i) {
                live_before(statements[i - 1], live);
            }

            for (std::size_t w = 0; w < holder_words_; ++w) {
                const std::uint64_t merged = live_in_[(b - 1) * holder_words_ + w] | live[w];
                changed = changed || merged != live_in_[(b - 1) * holder_words_ + w];
                live_in_[(b - 1) * holder_words_ + w] = merged;
            }
        }
    }
}

void Validator::block_liveness(std::uint32_t id) {
    const mir::BasicBlock& block = body_.blocks[id];
    const auto statements = body_.statements_of(block);

    live_after_.assign((statements.size() + 1) * holder_words_, 0);
    if (holder_words_ == 0) {
        return;
    }

    std::vector<std::uint64_t> live(holder_words_, 0);
    successors(block.terminator);
    for (const std::uint32_t target : succ_) {
        for (std::size_t w = 0; w < holder_words_; ++w) {
            live[w] |= live_in_[target * holder_words_ + w];
        }
    }

    std::ranges::copy(
        live,
        live_after_.begin() + static_cast<std::ptrdiff_t>(statements.size() * holder_words_)
    );
    live_before(block.terminator, live);

    for (std::size_t i = statements.size(); i > 0; --i) {
        std::ranges::copy(
            live,
            live_after_.begin() + static_cast<std::ptrdiff_t>((i - 1) * holder_words_)
        );
        live_before(statements[i - 1], live);
    }
}

}
