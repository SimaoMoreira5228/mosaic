#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "own_fixture.hpp"

namespace mosaic::own {

namespace {

constexpr std::string_view accepted =
    "fn moves(flag: bool) { var a = Buffer.allocate(1);"
    " if flag { consume(move(a)); } else { a.read(); } }"
    "fn borrows() { var c = Buffer.allocate(1); let v = &c; if pick() { v.read(); }"
    " let w = &mut c; w.write(\"x\"); }"
    "fn drops(flag: bool) { var g = Guarded { left: Buffer.allocate(1),"
    " right: Buffer.allocate(2) }; if flag { let other = move(g); } }"
    "fn looped() { var n = 0; while n < 3 { var b = Buffer.allocate(8); b.read();"
    " consume(move(b)); n += 1; } }"
    "fn deferred() -> Result<Buffer, Failure> { var d = Buffer.allocate(1);"
    " errdefer d.deinit(); try setup(&mut d); return Ok(move(d)); }";

}

TEST(Validator, AcceptsEveryAnalysisTheCheckerAccepts) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    for (const std::string_view name : {"moves", "borrows", "drops", "looped", "deferred"}) {
        const Analyzed result(program, name);
        ASSERT_TRUE(result.clean) << name;

        const std::vector<ValidationError> errors =
            validate(*result.body, program.env(), result.analyzer.facts());
        for (const ValidationError& error : errors) {
            ADD_FAILURE() << name << ": " << error.message;
        }
    }
}

TEST(Validator, RejectsAClaimThatForgetsAMovedState) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "moves");
    ASSERT_TRUE(result.clean);

    Facts facts = result.analyzer.facts();
    bool changed = false;
    for (std::uint8_t& state : facts.path_entry) {
        if ((state & place_state::moved) != 0) {
            state = static_cast<std::uint8_t>(state & ~place_state::moved);
            changed = true;
        }
    }

    ASSERT_TRUE(changed);
    EXPECT_FALSE(validate(*result.body, program.env(), facts).empty());
}

TEST(Validator, RejectsAClaimThatForgetsALoan) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "borrows");
    ASSERT_TRUE(result.clean);

    Facts facts = result.analyzer.facts();
    bool changed = false;
    for (std::uint64_t& word : facts.loan_entry) {
        changed = changed || word != 0;
        word = 0;
    }

    ASSERT_TRUE(changed);
    EXPECT_FALSE(validate(*result.body, program.env(), facts).empty());
}

TEST(Validator, RejectsAWrongDropResolution) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "drops");
    ASSERT_TRUE(result.clean);

    Facts facts = result.analyzer.facts();
    bool changed = false;
    for (DropMode& mode : facts.drops) {
        if (mode != DropMode::Unreached) {
            mode = mode == DropMode::Always ? DropMode::Never : DropMode::Always;
            changed = true;
        }
    }

    ASSERT_TRUE(changed);
    EXPECT_FALSE(validate(*result.body, program.env(), facts).empty());
}

TEST(Validator, RejectsAnObligationClaimThatForgetsPending) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "deferred");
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

TEST(Validator, RejectsAnUnreachableSuccessor) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "looped");
    ASSERT_TRUE(result.clean);

    Facts facts = result.analyzer.facts();
    ASSERT_GT(facts.reachable.size(), 2U);
    facts.reachable[1] = 0;
    EXPECT_FALSE(validate(*result.body, program.env(), facts).empty());
}

TEST(Validator, RejectsAMissingHolder) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "borrows");
    ASSERT_TRUE(result.clean);

    Facts facts = result.analyzer.facts();
    for (std::uint32_t& slot : facts.holder_of) {
        slot = none;
    }
    EXPECT_FALSE(validate(*result.body, program.env(), facts).empty());
}

TEST(Validator, ChecksEveryBodyOfAPackageWhenAsked) {
    const Program program{std::string{accepted}};
    ASSERT_TRUE(program.ready);

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 0U);
    EXPECT_EQ(outcome.invalid, 0U);
    EXPECT_FALSE(diagnostics.has_errors());
}

TEST(Validator, AcceptsDesignatedOriginAndAggregateViews) {
    const Program program(
        "struct Bag { items: u64[4]; }"
        "extend Bag {"
        " fn pick(&self, key: &u64) -> &u64 { return &self.items[*key as usize]; }"
        " fn find(&self, key: u64) -> &u64 { let probe = key; return self.pick(&probe); }"
        "}"
        "struct Views { a: &u64; b: &u64; }"
        "fn make(a: &u64, b: &u64) -> Views { return Views { a: a, b: b }; }"
        "fn first(value: &u64) -> &u64 { return value; }"
        "fn use(bag: &Bag, views: Views, value: &u64) -> u64 {"
        " return *bag.find(1) + *views.a + *views.b + *first(value); }"
    );
    ASSERT_TRUE(program.ready);

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 0U);
    EXPECT_EQ(outcome.invalid, 0U);
    EXPECT_FALSE(diagnostics.has_errors());
}

TEST(Validator, RejectsAReturnedViewFromANonDesignatedParameter) {
    const Program program(
        "struct Bag { items: u64[4]; }"
        "extend Bag { fn peek(&self, key: &u64) -> &u64 { return key; } }"
    );
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "peek");
    EXPECT_FALSE(result.clean);
    EXPECT_FALSE(validate(*result.body, program.env(), result.analyzer.facts()).empty());
}

TEST(Validator, RejectsFactsThatDropAParameterOrigin) {
    const Program program("fn first(value: &u64) -> &u64 { return value; }");
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "first");
    ASSERT_TRUE(result.clean);

    Facts facts = result.analyzer.facts();
    bool changed = false;
    for (std::uint64_t& word : facts.loan_entry) {
        changed = changed || word != 0;
        word = 0;
    }

    ASSERT_TRUE(changed);
    EXPECT_FALSE(validate(*result.body, program.env(), facts).empty());
}

TEST(Validator, RejectsFactsThatForgeAParameterOrigin) {
    const Program program("fn first(value: &u64) -> &u64 { return value; }");
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "first");
    ASSERT_TRUE(result.clean);

    Facts facts = result.analyzer.facts();
    const std::uint32_t real_loans = static_cast<std::uint32_t>(facts.loan_statement.size());
    bool changed = false;
    for (std::uint32_t slot = 0; slot < facts.holders.size(); ++slot) {
        if (facts.holders[slot].value != mir::Body::return_local.value) {
            continue;
        }
        const std::uint32_t id = real_loans;
        facts.loan_entry[slot * facts.loan_words + id / 64] |= std::uint64_t{1} << (id % 64);
        changed = true;
    }

    ASSERT_TRUE(changed);
    EXPECT_FALSE(validate(*result.body, program.env(), facts).empty());
}

TEST(Validator, RejectsFactsThatMoveAParameterOriginToAnotherParameter) {
    const Program program(
        "struct Views { a: &u64; b: &u64; }"
        "fn make(a: &u64, b: &u64) -> Views { return Views { a: a, b: b }; }"
    );
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "make");
    ASSERT_TRUE(result.clean);

    Facts facts = result.analyzer.facts();
    const std::uint32_t second = static_cast<std::uint32_t>(facts.loan_statement.size()) + 1;
    bool changed = false;
    for (std::uint32_t slot = 0; slot < facts.holders.size(); ++slot) {
        if (facts.holders[slot].value != 1) {
            continue;
        }
        facts.loan_entry[slot * facts.loan_words + second / 64] |= std::uint64_t{1}
            << (second % 64);
        changed = true;
    }

    ASSERT_TRUE(changed);
    EXPECT_FALSE(validate(*result.body, program.env(), facts).empty());
}

TEST(Validator, ReplayFindsAReferenceThatOutlivesItsBlock) {
    const Program program(
        "fn outlives(base: &Buffer) -> usize { var chosen = base;"
        " { let inner = Buffer.allocate(1); chosen = &inner; } return chosen.read(); }"
    );
    ASSERT_TRUE(program.ready);

    const Analyzed result(program, "outlives");
    ASSERT_FALSE(result.clean);
    EXPECT_FALSE(validate(*result.body, program.env(), result.analyzer.facts()).empty());
}

}
