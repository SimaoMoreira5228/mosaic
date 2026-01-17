#include <variant>

#include "analyze/analyzer.hpp"
#include "analyze/bits.hpp"
#include "analyze/walk.hpp"
#include "ir/successors.hpp"

namespace mosaic::own {

void Analyzer::use_local(mir::LocalId local, std::uint64_t* live) const {
    const std::uint32_t holder = facts_.holder_of[local.value];
    if (holder != none) {
        bit_set(live, holder);
    }
}

void Analyzer::use_place(const mir::Place& place, std::uint64_t* live) const {
    use_local(place.local, live);

    for (const mir::Projection& projection : body_->projections_of(place)) {
        if (projection.kind == mir::ProjectionKind::Index) {
            use_local(mir::LocalId{projection.value}, live);
        }
    }
}

void Analyzer::kill_dest(const mir::Place& place, std::uint64_t* live) const {
    if (!place.projections.empty()) {
        use_place(place, live);
        return;
    }

    const std::uint32_t holder = facts_.holder_of[place.local.value];
    if (holder != none) {
        bit_clear(live, holder);
    }
}

void Analyzer::live_through(const mir::Statement& statement, std::uint64_t* live) const {
    const auto* assign = std::get_if<mir::Assign>(&statement.data);
    if (assign == nullptr) {
        return;
    }

    kill_dest(assign->dest, live);
    each_rvalue_place(*body_, assign->value, [&](const mir::Place& place) {
        use_place(place, live);
    });
}

void Analyzer::live_through(const mir::Terminator& terminator, std::uint64_t* live) const {
    if (const mir::Place* dest = terminator_dest(terminator)) {
        kill_dest(*dest, live);
    }

    if (std::holds_alternative<mir::Return>(terminator.data)) {
        use_local(mir::Body::return_local, live);
    }
    each_terminator_place(*body_, terminator, [&](const mir::Place& place) {
        use_place(place, live);
    });
}

void Analyzer::compute_liveness() {
    const mir::Body& body = *body_;
    const std::size_t words = holder_words_;
    const std::size_t blocks = body.blocks.size();

    live_in_.assign(blocks * words, 0);
    live_scratch_.assign(words, 0);
    if (words == 0) {
        return;
    }

    bool changed = true;
    while (changed) {
        changed = false;

        for (std::size_t b = blocks; b > 0; --b) {
            const mir::BasicBlock& block = body.blocks[b - 1];
            std::uint64_t* live = live_scratch_.data();

            bit_zero(live, words);
            mir::for_each_successor(body, block.terminator, [&](mir::BlockId target) {
                static_cast<void>(bit_merge(live, live_in_.data() + (target.value * words), words));
            });

            live_through(block.terminator, live);
            const std::span<const mir::Statement> statements = body.statements_of(block);
            for (std::size_t i = statements.size(); i > 0; --i) {
                live_through(statements[i - 1], live);
            }

            changed = bit_merge(live_in_.data() + ((b - 1) * words), live, words) || changed;
        }
    }
}

void Analyzer::prepare_liveness(std::uint32_t block_id) {
    const mir::Body& body = *body_;
    const mir::BasicBlock& block = body.blocks[block_id];
    const std::span<const mir::Statement> statements = body.statements_of(block);
    const std::size_t words = holder_words_;
    const std::size_t count = statements.size();

    live_after_.assign((count + 1) * words, 0);
    if (words == 0) {
        return;
    }

    std::uint64_t* current = live_scratch_.data();
    bit_zero(current, words);
    mir::for_each_successor(body, block.terminator, [&](mir::BlockId target) {
        static_cast<void>(bit_merge(current, live_in_.data() + (target.value * words), words));
    });

    bit_copy(live_after_.data() + (count * words), current, words);
    live_through(block.terminator, current);

    for (std::size_t i = count; i > 0; --i) {
        bit_copy(live_after_.data() + ((i - 1) * words), current, words);
        live_through(statements[i - 1], current);
    }
}

}
