#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "own_fixture.hpp"

namespace mosaic::own {

namespace {

constexpr std::string_view accepted =
    "fn guarded() -> Result<Ticket, Failure> { var b = Buffer.allocate(1);"
    " let t = Ticket.issue(); errdefer { spend(t); } try setup(&mut b); return Ok(t); }"
    "fn pinned() { let t = Ticket.issue(); defer { spend(t); } pick(); }"
    "fn stacked() -> Result<Wallet, Failure> { var b = Buffer.allocate(1);"
    " let first = Ticket.issue(); errdefer { spend(first); } try setup(&mut b);"
    " let second = Ticket.issue(); errdefer { spend(second); } try setup(&mut b);"
    " spend(second); return Ok(Wallet { ticket: first, coins: 1 }); }"
    "fn consumed_on_success() -> Result<void, Failure> { var b = Buffer.allocate(1);"
    " let t = Ticket.issue(); errdefer { spend(t); } try setup(&mut b); spend(t); return Ok(); }"
    "fn mixed() -> Result<void, Failure> { var b = Buffer.allocate(1);"
    " let kept = Ticket.issue(); let failed = Ticket.issue(); defer { spend(kept); }"
    " errdefer { spend(failed); } try setup(&mut b); spend(failed); return Ok(); }";

}

TEST(LateDefer, DeferredBlocksMayConsumeLinearPlaces) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    for (const std::string_view name :
         {"guarded", "pinned", "stacked", "consumed_on_success", "mixed"}) {
        EXPECT_TRUE(program.codes(name).empty()) << name;
    }
}

TEST(LateDefer, AnErrdeferThatNothingDischargesLeaksOnSuccess) {
    const Program program(
        "fn leaks() -> Result<void, Failure> { var b = Buffer.allocate(1);"
        " let t = Ticket.issue(); errdefer { spend(t); } try setup(&mut b); return Ok(); }"
    );
    ASSERT_TRUE(program.ready);

    EXPECT_TRUE(has_code(program.codes("leaks"), "E-OWN-UNCONSUMED"));
}

TEST(LateDefer, ConsumingDirectlyAndInAPlainDeferIsRejected) {
    const Program program(
        "fn twice() { let t = Ticket.issue(); defer { spend(t); } spend(t); }"
        "fn returned() -> Ticket { let t = Ticket.issue(); defer { spend(t); } return t; }"
    );
    ASSERT_TRUE(program.ready);

    EXPECT_TRUE(has_code(program.codes("twice"), "E-MOVE-USE"));
    EXPECT_TRUE(has_code(program.codes("returned"), "E-MOVE-USE"));
}

TEST(LateDefer, MovingTheValueBeforeALaterFailureIsRejected) {
    const Program program(
        "fn too_early() -> Result<void, Failure> { var b = Buffer.allocate(1);"
        " let t = Ticket.issue(); errdefer { spend(t); } spend(t); try setup(&mut b);"
        " return Ok(); }"
    );
    ASSERT_TRUE(program.ready);

    EXPECT_TRUE(has_code(program.codes("too_early"), "E-MOVE-USE"));
}

TEST(LateDefer, ADeferInsideABranchDoesNotCoverTheOuterValue) {
    const Program program(
        "fn narrow(flag: bool) { let t = Ticket.issue(); if flag { defer { spend(t); } } }"
    );
    ASSERT_TRUE(program.ready);

    EXPECT_FALSE(program.codes("narrow").empty());
}

TEST(LateDefer, TheCallFormStillEvaluatesAtRegistration) {
    const Program program(
        "fn early() -> Result<Ticket, Failure> { var b = Buffer.allocate(1);"
        " let t = Ticket.issue(); errdefer spend(t); try setup(&mut b); return Ok(t); }"
    );
    ASSERT_TRUE(program.ready);

    EXPECT_TRUE(has_code(program.codes("early"), "E-MOVE-USE"));
}

TEST(LateDefer, EveryAcceptedBodyIsValidated) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 0U);
    EXPECT_EQ(outcome.invalid, 0U);
    EXPECT_FALSE(diagnostics.has_errors());
}

TEST(LateDeferValidator, RejectsAClaimThatForgetsThePendingErrdefer) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "guarded");
    ASSERT_TRUE(result.clean);

    Facts facts = result.analyzer.facts();
    bool changed = false;
    for (std::uint8_t& state : facts.obligation_entry) {
        if ((state & obligation_state::pending) != 0) {
            state = obligation_state::idle;
            changed = true;
        }
    }

    ASSERT_TRUE(changed);
    EXPECT_FALSE(validate(*result.body, program.env(), facts).empty());
}

TEST(LateDeferValidator, RejectsAClaimThatKeepsTheValueAfterTheDeferredConsume) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "pinned");
    ASSERT_TRUE(result.clean);

    Facts facts = result.analyzer.facts();
    bool changed = false;
    for (std::uint8_t& state : facts.path_entry) {
        if ((state & place_state::moved) != 0) {
            state = place_state::available;
            changed = true;
        }
    }

    ASSERT_TRUE(changed);
    EXPECT_FALSE(validate(*result.body, program.env(), facts).empty());
}

TEST(LateDeferValidator, RejectsAClaimThatForgetsTheErrorPathConsume) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "consumed_on_success");
    ASSERT_TRUE(result.clean);

    Facts facts = result.analyzer.facts();
    for (std::uint8_t& state : facts.path_entry) {
        state = static_cast<std::uint8_t>(state & ~place_state::moved);
    }
    EXPECT_FALSE(validate(*result.body, program.env(), facts).empty());
}

}
