#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "own_fixture.hpp"

namespace mosaic::own {

namespace {

constexpr std::string_view accepted =
    "struct Slot<T: Linear> { value: T; }"
    "fn pass<T: Linear>(value: T) -> T { return value; }"
    "fn wrap<T: Linear>(value: T) -> Slot<T> { return Slot { value: value }; }"
    "fn unwrap<T: Linear>(slot: Slot<T>) -> T { let Slot { value } = slot; return value; }"
    "fn forward<T: Linear>(value: T) -> T { return pass(value); }"
    "struct Duo<T: Linear> { left: T; right: T; }"
    "fn ordered<T: Linear>(flag: bool, first: T, second: T) -> Duo<T> {"
    " if flag { return Duo { left: first, right: second }; }"
    " return Duo { left: second, right: first }; }"
    "fn joined<T: Linear>(flag: bool, value: T) -> T { var held = value;"
    " if flag { held = pass(held); } return held; }"
    "fn exchange<T: Linear>(place: &mut T, value: T) -> T { let slot = place as raw<T>;"
    " unsafe { let old = ptr_read(slot); ptr_write(slot, value); return old; } }"
    "fn affine_keeps_gluing<T>(value: T) -> T { return value; }"
    "fn instantiated() { let ticket = pass(Ticket.issue()); spend(ticket); }";

}

TEST(GenericLinear, ConsumedParametersAreAccepted) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    for (const std::string_view name :
         {"pass",
          "wrap",
          "unwrap",
          "forward",
          "ordered",
          "joined",
          "exchange",
          "affine_keeps_gluing",
          "instantiated"}) {
        EXPECT_TRUE(program.codes(name).empty()) << name;
    }
}

TEST(GenericLinear, ADroppedParameterIsUnconsumed) {
    const Program program(
        "fn dropped<T: Linear>(value: T) { }"
        "fn borrowed_only<T: Linear>(value: &T) { }"
        "fn forgotten_local<T: Linear>(value: T) { let again = value; }"
    );
    ASSERT_TRUE(program.ready);

    EXPECT_TRUE(has_code(program.codes("dropped"), "E-OWN-UNCONSUMED"));
    EXPECT_TRUE(program.codes("borrowed_only").empty());
    EXPECT_TRUE(has_code(program.codes("forgotten_local"), "E-OWN-UNCONSUMED"));
}

TEST(GenericLinear, AParameterConsumedOnOneBranchIsAJoinError) {
    const Program program(
        "fn one_branch<T: Linear>(flag: bool, value: T) -> Option<T> {"
        " if flag { return Some(value); } return None; }"
    );
    ASSERT_TRUE(program.ready);

    EXPECT_TRUE(has_code(program.codes("one_branch"), "E-OWN-UNCONSUMED"));
}

TEST(GenericLinear, AParameterCannotBeUsedTwice) {
    const Program program(
        "fn twice<T: Linear>(value: T) -> Option<T> { let first = value; let second = value;"
        " return Some(first); }"
    );
    ASSERT_TRUE(program.ready);

    EXPECT_TRUE(has_code(program.codes("twice"), "E-MOVE-USE"));
}

TEST(GenericLinear, OverwritingThroughAReferenceIsRejected) {
    const Program program("fn overwritten<T: Linear>(place: &mut T, value: T) { *place = value; }");
    ASSERT_TRUE(program.ready);

    EXPECT_TRUE(has_code(program.codes("overwritten"), "E-OWN-UNCONSUMED"));
}

TEST(GenericLinear, EveryAcceptedBodyIsValidated) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 0U);
    EXPECT_EQ(outcome.invalid, 0U);
    EXPECT_FALSE(diagnostics.has_errors());
}

TEST(GenericLinearValidator, RejectsAClaimThatForgetsTheMove) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "forward");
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

TEST(GenericLinearValidator, RejectsAClaimThatKeepsTheValueAfterTheBranchJoin) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "joined");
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

TEST(GenericDetached, OwnershipAndValidationStillRun) {
    const Program program(
        "struct Payload { value: i32; pub fn drop(&mut self) {} }"
        "struct Wrapper<T: Detached> { value: T; }"
        "fn send<T: Detached>(value: T) { let moved = value; }"
        "fn wrap<T: Detached>(value: T) -> Wrapper<T> { return Wrapper { value: value }; }"
        "fn pass<T: Detached>(value: T) { send(wrap(value)); }"
        "fn misuse(value: Payload) { send(value); send(value); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("pass").empty());
    EXPECT_TRUE(has_code(program.codes("misuse"), "E-MOVE-USE"));

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.invalid, 0U);
}

}
