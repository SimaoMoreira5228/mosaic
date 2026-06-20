#include "lower/function/builder.hpp"

#include <type_traits>
#include <utility>
#include <variant>

#include "ir/successors.hpp"

namespace mosaic::mir {

BodyBuilder::BodyBuilder(Body& body) : body_(body) {
    const BlockId entry = new_block();
    predecessors_[entry.value] = 1;
    static_cast<void>(enter(entry));
}

LocalId BodyBuilder::new_local(const LocalDecl& decl) {
    const LocalId id{static_cast<std::uint32_t>(body_.locals.size())};
    body_.locals.push_back(decl);
    return id;
}

LocalId BodyBuilder::new_temp(sema::TypeRef type) {
    return new_local(LocalDecl{.type = type, .kind = LocalKind::Temp});
}

BlockId BodyBuilder::new_block() {
    const BlockId id{static_cast<std::uint32_t>(body_.blocks.size())};
    body_.blocks.push_back(BasicBlock{});
    predecessors_.push_back(0);
    return id;
}

BlockId BodyBuilder::trap_block(TrapKind kind) {
    BlockId& slot = traps_[static_cast<std::size_t>(kind)];
    if (!slot.valid()) {
        slot = new_block();
        body_.blocks[slot.value].terminator = Terminator{.span = {}, .data = Trap{.kind = kind}};
    }
    return slot;
}

BlockId BodyBuilder::unreachable_block() {
    if (!unreachable_.valid()) {
        unreachable_ = new_block();
        body_.blocks[unreachable_.value].terminator = Terminator{.span = {}, .data = Unreachable{}};
    }
    return unreachable_;
}

bool BodyBuilder::enter(BlockId block) {
    if (predecessors_[block.value] == 0) {
        current_ = BlockId{};
        return false;
    }

    current_ = block;
    open_.clear();
    return true;
}

void BodyBuilder::emit(base::Span span, StatementData data) {
    if (!live()) {
        return;
    }
    open_.push_back(Statement{.span = span, .data = data});
}

void BodyBuilder::terminate(base::Span span, TerminatorData data) {
    if (!live()) {
        return;
    }

    BasicBlock& block = body_.blocks[current_.value];
    block.statements = body_.statements.add(open_);
    block.terminator = Terminator{.span = span, .data = data};

    for_each_successor(body_, block.terminator, [&](BlockId target) {
        ++predecessors_[target.value];
    });

    open_.clear();
    current_ = BlockId{};
}

Place BodyBuilder::place(LocalId local) {
    return Place{.local = local, .projections = {}};
}

Place BodyBuilder::place(LocalId local, std::span<const Projection> projections) {
    return Place{.local = local, .projections = body_.projections.add(projections)};
}

Place BodyBuilder::project(const Place& base, const Projection& projection) {
    std::vector<Projection> all(
        body_.projections_of(base).begin(),
        body_.projections_of(base).end()
    );
    all.push_back(projection);
    return place(base.local, all);
}

Operand BodyBuilder::constant_operand(const Constant& constant) {
    const ConstId id{static_cast<std::uint32_t>(body_.constants.size())};
    body_.constants.push_back(constant);
    return Operand{.kind = OperandKind::Constant, .place = {}, .constant = id};
}

List<Operand> BodyBuilder::add_operands(std::span<const Operand> operands) {
    return body_.operands.add(operands);
}

ObligationId BodyBuilder::add_obligation(const Obligation& obligation) {
    const ObligationId id{static_cast<std::uint32_t>(body_.obligations.size())};
    body_.obligations.push_back(obligation);
    return id;
}

front::ByteRange BodyBuilder::add_text(std::string_view text) {
    const front::ByteRange range{
        .start = static_cast<std::uint32_t>(body_.strings.size()),
        .count = static_cast<std::uint32_t>(text.size()),
    };
    body_.strings += text;
    return range;
}

void BodyBuilder::finish() {
    prune();
}

void BodyBuilder::prune() {
    const std::size_t count = body_.blocks.size();
    std::vector<bool> reachable(count, false);
    std::vector<BlockId> work;
    work.push_back(Body::entry);
    reachable[Body::entry.value] = true;

    while (!work.empty()) {
        const BlockId block = work.back();
        work.pop_back();

        for_each_successor(body_, body_.blocks[block.value].terminator, [&](BlockId target) {
            if (!reachable[target.value]) {
                reachable[target.value] = true;
                work.push_back(target);
            }
        });
    }

    std::vector<std::uint32_t> remap(count, BlockId::none);
    std::uint32_t next = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (reachable[i]) {
            remap[i] = next++;
        }
    }

    if (next == count) {
        return;
    }

    const auto fix = [&](BlockId& target) {
        if (target.valid()) {
            target.value = remap[target.value];
        }
    };

    std::vector<BasicBlock> kept;
    kept.reserve(next);
    for (std::size_t i = 0; i < count; ++i) {
        if (!reachable[i]) {
            continue;
        }

        BasicBlock block = body_.blocks[i];
        std::visit(
            [&](auto& data) {
                using T = std::decay_t<decltype(data)>;

                if constexpr (std::is_same_v<T, Goto> || std::is_same_v<T, Call>) {
                    fix(data.target);
                } else if constexpr (std::is_same_v<T, Branch>) {
                    fix(data.then_block);
                    fix(data.else_block);
                } else if constexpr (std::is_same_v<T, Switch>) {
                    for (SwitchCase& arm : body_.cases.mutate(data.cases)) {
                        fix(arm.target);
                    }
                    fix(data.otherwise);
                } else if constexpr (std::is_same_v<T, Checked>) {
                    fix(data.target);
                    fix(data.trap);
                }
            },
            block.terminator.data
        );
        kept.push_back(block);
    }

    body_.blocks = std::move(kept);
}

}
