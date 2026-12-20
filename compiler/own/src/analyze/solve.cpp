#include <algorithm>

#include "analyze/analyzer.hpp"
#include "analyze/bits.hpp"
#include "borrow_origin.hpp"
#include "ir/successors.hpp"

namespace mosaic::own {

Analyzer::Analyzer(
    const mir::Env& env,
    base::Diagnostics& diagnostics,
    const ViewStorageSummaries* summaries
) :
    env_(env), diagnostics_(diagnostics), summaries_(summaries),
    drop_symbol_(env.interner.find("drop")) {
}

void Analyzer::set_report(OwnershipReport* report, std::uint32_t body_index) {
    ownership_report_ = report;
    report_body_ = report != nullptr && body_index < report->bodies.size()
        ? &report->bodies[body_index]
        : nullptr;
}

bool Analyzer::run(const mir::Body& body) {
    body_ = &body;
    file_ = env_.package.units[body.unit].file;
    facts_.clear();
    report_ = false;
    errors_ = 0;
    reported_.clear();

    if (body.blocks.empty()) {
        return true;
    }

    build_paths();
    build_holders();
    build_loans();
    build_captures();

    solve();
    report_pass();
    return errors_ == 0;
}

void Analyzer::init_entry() {
    const mir::Body& body = *body_;
    const std::size_t paths = facts_.paths.size();

    state_.paths.assign(paths, place_state::available);
    state_.obligations.assign(body.obligations.size(), obligation_state::idle);
    state_.loans.assign(facts_.holders.size() * facts_.loan_words, 0);

    const std::uint32_t param_loans = param_loan_count(body);
    const std::uint32_t real_loans = static_cast<std::uint32_t>(loans_.size());
    for (std::uint32_t arg = 1; arg <= param_loans; ++arg) {
        const std::uint32_t holder = facts_.holder_of[arg];
        if (holder == none) {
            continue;
        }
        const std::uint32_t id = param_loan_id(real_loans, mir::LocalId{arg});
        const std::size_t offset = static_cast<std::size_t>(holder) * facts_.loan_words;
        bit_set(state_.loans.data() + offset, id);
    }

    for (std::uint32_t local = 0; local < body.locals.size(); ++local) {
        const bool given = body.locals[local].kind == mir::LocalKind::Arg;
        if (given) {
            continue;
        }

        const std::uint32_t root = facts_.root_of[local];
        for (std::uint32_t i = root; i < facts_.paths[root].end; ++i) {
            state_.paths[i] = place_state::uninitialized;
        }
    }
}

void Analyzer::load_entry(std::uint32_t block) {
    const std::size_t paths = facts_.paths.size();
    const std::size_t obligations = body_->obligations.size();
    const std::size_t loans = facts_.holders.size() * facts_.loan_words;

    std::copy_n(facts_.path_entry.data() + (block * paths), paths, state_.paths.begin());
    std::copy_n(
        facts_.obligation_entry.data() + (block * obligations),
        obligations,
        state_.obligations.begin()
    );
    std::copy_n(facts_.loan_entry.data() + (block * loans), loans, state_.loans.begin());
}

void Analyzer::merge_into(std::uint32_t target) {
    const std::size_t paths = facts_.paths.size();
    const std::size_t obligations = body_->obligations.size();
    const std::size_t loans = facts_.holders.size() * facts_.loan_words;

    std::uint8_t* path_entry = facts_.path_entry.data() + (target * paths);
    std::uint8_t* obligation_entry = facts_.obligation_entry.data() + (target * obligations);
    std::uint64_t* loan_entry = facts_.loan_entry.data() + (target * loans);

    if (facts_.reachable[target] == 0) {
        facts_.reachable[target] = 1;
        std::copy_n(state_.paths.begin(), paths, path_entry);
        std::copy_n(state_.obligations.begin(), obligations, obligation_entry);
        std::copy_n(state_.loans.begin(), loans, loan_entry);
    } else {
        bool changed = false;
        for (std::size_t i = 0; i < paths; ++i) {
            const auto merged = static_cast<std::uint8_t>(path_entry[i] | state_.paths[i]);
            changed = changed || merged != path_entry[i];
            path_entry[i] = merged;
        }
        for (std::size_t i = 0; i < obligations; ++i) {
            const auto merged =
                static_cast<std::uint8_t>(obligation_entry[i] | state_.obligations[i]);
            changed = changed || merged != obligation_entry[i];
            obligation_entry[i] = merged;
        }
        changed = bit_merge(loan_entry, state_.loans.data(), loans) || changed;

        if (!changed) {
            return;
        }
    }

    if (queued_[target] == 0) {
        queued_[target] = 1;
        worklist_.push_back(target);
    }
}

void Analyzer::record_point(base::Span span) {
    if (!report_ || report_body_ == nullptr) {
        return;
    }

    std::vector<OwnershipState> locals(facts_.root_of.size(), OwnershipState::Unknown);
    for (std::size_t local = 0; local < facts_.root_of.size(); ++local) {
        const std::uint32_t root = facts_.root_of[local];
        if (root == none) {
            continue;
        }

        std::uint8_t combined = 0;
        bool tracked = false;
        for (std::uint32_t i = root; i < facts_.paths[root].end; ++i) {
            if (!facts_.paths[i].tracked) {
                continue;
            }
            tracked = true;
            combined |= state_.paths[i];
        }
        if (!tracked) {
            continue;
        }

        const bool available = (combined & place_state::available) != 0;
        const bool moved = (combined & place_state::moved) != 0;
        const bool consumed = (combined & place_state::consumed) != 0;
        const bool uninitialized = (combined & place_state::uninitialized) != 0;

        if (available && (moved || consumed)) {
            locals[local] = OwnershipState::MaybeMoved;
        } else if (moved) {
            locals[local] = OwnershipState::Moved;
        } else if (consumed) {
            locals[local] = OwnershipState::Consumed;
        } else if (available) {
            locals[local] = OwnershipState::Available;
        } else if (uninitialized) {
            locals[local] = OwnershipState::Uninitialized;
        }
    }

    report_body_->points.push_back(OwnershipPoint{.span = span, .locals = std::move(locals)});
}

void Analyzer::run_block(std::uint32_t block_id) {
    const mir::BasicBlock& block = body_->blocks[block_id];
    const std::span<const mir::Statement> statements = body_->statements_of(block);
    const std::size_t words = holder_words_;

    block_ = block_id;
    for (std::uint32_t i = 0; i < statements.size(); ++i) {
        index_ = i;
        span_ = statements[i].span;
        if (report_ && words != 0) {
            after_ = live_after_.data() + (i * words);
        }
        record_point(statements[i].span);
        transfer(statements[i], block.statements.start + i);
    }

    index_ = static_cast<std::uint32_t>(statements.size());
    span_ = block.terminator.span;
    if (report_ && words != 0) {
        after_ = live_after_.data() + (statements.size() * words);
    }
    record_point(block.terminator.span);
    transfer(block.terminator);
}

void Analyzer::solve() {
    const mir::Body& body = *body_;
    const std::size_t blocks = body.blocks.size();
    const std::size_t paths = facts_.paths.size();
    const std::size_t obligations = body.obligations.size();
    const std::size_t loans = facts_.holders.size() * facts_.loan_words;

    facts_.reachable.assign(blocks, 0);
    facts_.path_entry.assign(blocks * paths, 0);
    facts_.obligation_entry.assign(blocks * obligations, 0);
    facts_.loan_entry.assign(blocks * loans, 0);
    queued_.assign(blocks, 0);
    worklist_.clear();
    incoming_.assign(facts_.loan_words, 0);
    live_loans_.assign(facts_.loan_words, 0);
    live_weak_.assign(facts_.loan_words, 0);

    init_entry();
    merge_into(0);

    while (!worklist_.empty()) {
        const std::uint32_t block = worklist_.back();
        worklist_.pop_back();
        queued_[block] = 0;

        load_entry(block);
        run_block(block);

        mir::for_each_successor(body, body.blocks[block].terminator, [&](mir::BlockId target) {
            merge_into(target.value);
        });
    }
}

void Analyzer::report_pass() {
    facts_.drops.assign(body_->statements.size(), DropMode::Unreached);
    compute_liveness();

    report_ = true;
    for (std::uint32_t block = 0; block < body_->blocks.size(); ++block) {
        if (facts_.reachable[block] == 0) {
            continue;
        }

        prepare_liveness(block);
        load_entry(block);
        run_block(block);
    }
    report_ = false;

    check_joins();
}

void Analyzer::check_joins() {
    const std::size_t obligations = body_->obligations.size();
    constexpr std::uint8_t both = obligation_state::idle | obligation_state::pending;

    for (std::uint32_t block = 0; block < body_->blocks.size(); ++block) {
        if (facts_.reachable[block] == 0) {
            continue;
        }

        const mir::BasicBlock& data = body_->blocks[block];
        const bool aborts = std::holds_alternative<mir::Trap>(data.terminator.data) ||
            std::holds_alternative<mir::Unreachable>(data.terminator.data);
        if (aborts) {
            continue;
        }

        const std::span<const mir::Statement> statements = body_->statements_of(data);
        const base::Span where = statements.empty() ? data.terminator.span : statements[0].span;

        for (std::size_t i = 0; i < obligations; ++i) {
            if (facts_.obligation_entry[block * obligations + i] != both) {
                continue;
            }

            const mir::Obligation& obligation = body_->obligations[i];
            error(
                code::cleanup_join,
                where,
                "cleanup obligation is pending on some paths into this point but not on others"
            );
            note(obligation.span, "registered here");
        }
    }
}

}
