#include <algorithm>
#include <format>
#include <variant>

#include "ir/successors.hpp"
#include "verify/verifier.hpp"

namespace mosaic::mir {

namespace {

bool is_trap_block(const Body& body, BlockId id) {
    const TerminatorData& data = body.block(id).terminator.data;
    return std::holds_alternative<Trap>(data) || std::holds_alternative<Unreachable>(data);
}

}

void Verifier::walk_block(
    BlockId id,
    std::vector<std::uint32_t>& stack,
    std::vector<BlockId>& work,
    std::vector<std::vector<std::uint32_t>>& entries,
    std::vector<bool>& seen
) {
    block_ = id;
    statement_ = 0;

    for (const Statement& statement : body_.statements_of(body_.block(id))) {
        const auto* event = std::get_if<ObligationEvent>(&statement.data);
        if (event != nullptr) {
            const std::uint32_t obligation = event->id.value;

            if (event->action == ObligationAction::Register) {
                if (std::ranges::find(stack, obligation) != stack.end()) {
                    fail("obligation is registered twice on one path");
                }
                stack.push_back(obligation);
            } else if (stack.empty() || stack.back() != obligation) {
                fail("obligation is not discharged in LIFO order");
            } else {
                stack.pop_back();
            }

            const bool plain = body_.obligations[obligation].kind == ObligationKind::Defer;
            if (event->action == ObligationAction::Discharge && plain) {
                fail("a plain defer cannot be discharged without running");
            }
        }
        ++statement_;
    }

    const Terminator& terminator = body_.block(id).terminator;
    if (std::holds_alternative<Return>(terminator.data) && !stack.empty()) {
        fail("return leaves pending cleanup obligations");
    }

    for_each_successor(body_, terminator, [&](BlockId target) {
        if (is_trap_block(body_, target)) {
            return;
        }

        if (!seen[target.value]) {
            seen[target.value] = true;
            entries[target.value] = stack;
            work.push_back(target);
        } else if (entries[target.value] != stack) {
            block_ = target;
            fail("paths join with different pending obligations");
        }
    });
}

void Verifier::check_obligations() {
    std::vector<std::vector<std::uint32_t>> entries(body_.blocks.size());
    std::vector<bool> seen(body_.blocks.size(), false);
    std::vector<BlockId> work{Body::entry};
    seen[0] = true;

    while (!work.empty()) {
        const BlockId id = work.back();
        work.pop_back();

        std::vector<std::uint32_t> stack = entries[id.value];
        walk_block(id, stack, work, entries, seen);
    }
}

}
