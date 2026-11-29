#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "own_fixture.hpp"

namespace mosaic::own {

namespace {

std::size_t count_code(const std::vector<std::string>& codes, std::string_view code) {
    return static_cast<std::size_t>(std::ranges::count(codes, code));
}

constexpr std::string_view accepted =
    "fn consumed() { let t = Ticket.issue(); spend(t); }"
    "fn consumed_by_method() -> i32 { let t = Ticket.issue(); return t.redeem(); }"
    "fn branches(flag: bool) { let t = Ticket.issue();"
    " if flag { spend(t); } else { spend(t); } }"
    "fn returned() -> Ticket { let t = Ticket.issue(); return t; }"
    "fn destructured(w: Wallet) -> i32 { let Wallet { ticket, coins } = w;"
    " spend(ticket); return coins; }"
    "fn matched(t: Option<Ticket>) { match t { Some(x) => spend(x), None => {} } }"
    "fn deferred() { let t = Ticket.issue(); defer spend(t); }"
    "fn reassigned() { var t = Ticket.issue(); spend(t); t = Ticket.issue(); spend(t); }"
    "fn looped(flag: bool) { var t = Ticket.issue();"
    " while flag { spend(t); t = Ticket.issue(); } spend(t); }";

}

TEST(Linear, ConsumedValuesAreAccepted) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    for (const std::string_view name :
         {"consumed",
          "consumed_by_method",
          "branches",
          "returned",
          "destructured",
          "matched",
          "deferred",
          "reassigned",
          "looped"}) {
        EXPECT_TRUE(program.codes(name).empty()) << name;
    }
}

TEST(Linear, ForgottenValueIsUnconsumed) {
    const Program program(
        "fn forgotten() { let t = Ticket.issue(); }"
        "fn borrowed_only() { let t = Ticket.issue(); t.peek(); }"
    );
    ASSERT_TRUE(program.ready);

    EXPECT_EQ(program.codes("forgotten"), std::vector<std::string>{"E-OWN-UNCONSUMED"});
    EXPECT_EQ(program.codes("borrowed_only"), std::vector<std::string>{"E-OWN-UNCONSUMED"});
}

TEST(Linear, ConsumingOnOneBranchIsAJoinError) {
    const Program program(
        "fn one_branch(flag: bool) { let t = Ticket.issue(); if flag { spend(t); } }"
        "fn conditional_init(flag: bool) { var t: Ticket; if flag { t = Ticket.issue(); } }"
    );
    ASSERT_TRUE(program.ready);

    EXPECT_TRUE(has_code(program.codes("one_branch"), "E-OWN-JOIN"));
    EXPECT_TRUE(has_code(program.codes("conditional_init"), "E-OWN-JOIN"));
}

TEST(Linear, EveryEarlyExitMustConsume) {
    const Program program(
        "fn early_return(flag: bool) { let t = Ticket.issue(); if flag { return; } spend(t); }"
        "fn early_break() { while pick() { let t = Ticket.issue();"
        " if pick() { break; } spend(t); } }"
        "fn early_continue() { while pick() { let t = Ticket.issue();"
        " if pick() { continue; } spend(t); } }"
        "fn early_try() -> Result<void, Failure> { let t = Ticket.issue();"
        " var b = Buffer.allocate(1); try setup(&mut b); spend(t); return Ok(); }"
    );
    ASSERT_TRUE(program.ready);

    for (const std::string_view name :
         {"early_return", "early_break", "early_continue", "early_try"}) {
        EXPECT_TRUE(has_code(program.codes(name), "E-OWN-UNCONSUMED")) << name;
    }
}

TEST(Linear, LoopsCannotConsumeAnOuterValueTwice) {
    const Program program(
        "fn loop_consumes() { let t = Ticket.issue(); while pick() { spend(t); } }"
        "fn loop_consumes_and_leaves() { let t = Ticket.issue();"
        " while pick() { spend(t); break; } }"
    );
    ASSERT_TRUE(program.ready);

    const std::vector<std::string> codes = program.codes("loop_consumes");
    EXPECT_TRUE(has_code(codes, "E-MOVE-USE"));
    EXPECT_TRUE(has_code(codes, "E-OWN-JOIN"));
    EXPECT_FALSE(program.codes("loop_consumes_and_leaves").empty());
}

TEST(Linear, OverwritingAnAvailableValueIsRejected) {
    const Program program(
        "fn overwritten() { var t = Ticket.issue(); t = Ticket.issue(); spend(t); }"
    );
    ASSERT_TRUE(program.ready);

    EXPECT_EQ(count_code(program.codes("overwritten"), "E-OWN-UNCONSUMED"), 1U);
}

TEST(Linear, UnboundResultsAreRejected) {
    const Program program(
        "fn ignored() { Ticket.issue(); }"
        "fn wildcard() { let _ = Ticket.issue(); }"
    );
    ASSERT_TRUE(program.ready);

    EXPECT_TRUE(has_code(program.codes("ignored"), "E-OWN-UNCONSUMED"));
    EXPECT_TRUE(has_code(program.codes("wildcard"), "E-OWN-UNCONSUMED"));
}

TEST(Linear, ContainersOfLinearValuesAreLinear) {
    const Program program(
        "fn leaked_wallet(w: Wallet) { }"
        "fn leaked_field(w: Wallet) { let Wallet { coins, .. } = w; }"
        "fn partial_move(w: Wallet) { spend(w.ticket); }"
        "fn leaked_option(t: Option<Ticket>) { match t { Some(_) => {} None => {} } }"
    );
    ASSERT_TRUE(program.ready);

    EXPECT_TRUE(has_code(program.codes("leaked_wallet"), "E-OWN-UNCONSUMED"));
    EXPECT_TRUE(has_code(program.codes("leaked_field"), "E-OWN-UNCONSUMED"));
    EXPECT_TRUE(has_code(program.codes("partial_move"), "E-MOVE-PARTIAL-DROP"));
    EXPECT_TRUE(has_code(program.codes("leaked_option"), "E-OWN-UNCONSUMED"));
}

TEST(Linear, EveryAcceptedBodyIsValidated) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 0U);
    EXPECT_EQ(outcome.invalid, 0U);
    EXPECT_FALSE(diagnostics.has_errors());
}

TEST(LinearValidator, RejectsAClaimThatForgetsTheMove) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "consumed");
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

TEST(LinearValidator, RejectsAClaimThatForgetsTheBranchJoin) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "branches");
    ASSERT_TRUE(result.clean);

    Facts facts = result.analyzer.facts();
    bool changed = false;
    for (std::uint8_t& state : facts.path_entry) {
        if (state == place_state::moved) {
            state = place_state::available;
            changed = true;
        }
    }

    ASSERT_TRUE(changed);
    EXPECT_FALSE(validate(*result.body, program.env(), facts).empty());
}

TEST(LinearValidator, RejectsAClaimThatKeepsTheValueAfterTheDestructure) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "destructured");
    ASSERT_TRUE(result.clean);

    Facts facts = result.analyzer.facts();
    bool changed = false;
    for (std::uint8_t& state : facts.path_entry) {
        if ((state & place_state::consumed) != 0) {
            state = place_state::available;
            changed = true;
        }
    }

    ASSERT_TRUE(changed);
    EXPECT_FALSE(validate(*result.body, program.env(), facts).empty());
}

TEST(LinearValidator, RejectsAClaimThatSkipsTheLoopReassignment) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "looped");
    ASSERT_TRUE(result.clean);

    Facts facts = result.analyzer.facts();
    for (std::uint8_t& state : facts.path_entry) {
        state = static_cast<std::uint8_t>(state & ~place_state::moved);
    }
    EXPECT_FALSE(validate(*result.body, program.env(), facts).empty());
}

TEST(LinearTuples, TuplesWithLinearElementsAreLinear) {
    const Program program{
        "fn leaked() { let pair = (Ticket.issue(), 1); }"
        "fn spent() { let (ticket, count) = (Ticket.issue(), 1); spend(ticket); }"
        "fn returned() -> (Ticket, i32) { return (Ticket.issue(), 1); }"
        "fn handed_back(flag: bool) -> Result<void, (Ticket, Failure)> {"
        " let ticket = Ticket.issue();"
        " if flag { return Err((ticket, Failure.Failed)); }"
        " spend(ticket); return Ok(); }"
        "fn copied(pair: (i32, i32)) -> i32 { let again = pair; return pair.0 + again.1; }"
    };
    ASSERT_TRUE(program.ready);

    EXPECT_TRUE(has_code(program.codes("leaked"), "E-OWN-UNCONSUMED"));
    EXPECT_TRUE(program.codes("spent").empty());
    EXPECT_TRUE(program.codes("returned").empty());
    EXPECT_TRUE(program.codes("handed_back").empty());
    EXPECT_TRUE(program.codes("copied").empty());
}

TEST(Linear, ResultUnwrapConsumesLinearPayload) {
    const Program program(
        "extend<T: Linear, E> Result<T, E> {"
        " fn take_ok(self) -> T {"
        "  return match self { Ok(value) => value, Err(_) => unreachable() };"
        " }"
        "}"
        "fn open() -> Result<Ticket, i32>;"
        "fn ok() { let t = open().take_ok(); spend(t); }"
        "fn forgotten() { let t = open().take_ok(); }"
        "fn twice() { let t = open().take_ok(); spend(t); spend(t); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("ok").empty());
    EXPECT_TRUE(has_code(program.codes("forgotten"), "E-OWN-UNCONSUMED"));
    EXPECT_TRUE(has_code(program.codes("twice"), "E-MOVE-USE"));

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 2U);
    EXPECT_EQ(outcome.invalid, 0U);
}

}
