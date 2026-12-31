#include <gtest/gtest.h>

#include <array>
#include <string>
#include <vector>

#include "lower_fixture.hpp"

namespace mosaic::mir {

namespace {

constexpr sema::TypeRef i32_type = sema::TypeTable::primitive(sema::TypeKind::I32);
constexpr sema::TypeRef bool_type = sema::TypeTable::primitive(sema::TypeKind::Bool);
constexpr sema::TypeRef void_type = sema::TypeTable::primitive(sema::TypeKind::Void);
constexpr sema::TypeRef usize_type = sema::TypeTable::primitive(sema::TypeKind::Usize);

class Hand {
  public:
    Hand() : lowered_("fn main() {}"), body(sema::TypeTable::overlay(lowered_.typed.types)) {
        body.locals.push_back(LocalDecl{.type = void_type, .kind = LocalKind::Return});
    }

    LocalId local(sema::TypeRef type) {
        body.locals.push_back(LocalDecl{.type = type});
        return LocalId{static_cast<std::uint32_t>(body.locals.size() - 1)};
    }

    BlockId block(std::vector<Statement> statements, TerminatorData terminator) {
        body.blocks.push_back(
            BasicBlock{
                .statements = body.statements.add(statements),
                .terminator = Terminator{.span = {}, .data = terminator},
            }
        );
        return BlockId{static_cast<std::uint32_t>(body.blocks.size() - 1)};
    }

    Operand constant(ConstKind kind, sema::TypeRef type, std::uint64_t bits = 0) {
        body.constants.push_back(Constant{.kind = kind, .type = type, .bits = bits});
        return Operand{
            .kind = OperandKind::Constant,
            .place = {},
            .constant = ConstId{static_cast<std::uint32_t>(body.constants.size() - 1)},
        };
    }

    Operand copy(LocalId id) {
        return Operand{.kind = OperandKind::Copy, .place = Place{.local = id, .projections = {}}};
    }

    Place place(LocalId id) {
        return Place{.local = id, .projections = {}};
    }

    Statement assign(LocalId dest, Rvalue value) {
        return Statement{.span = {}, .data = Assign{.dest = place(dest), .value = value}};
    }

    Statement event(ObligationAction action, std::uint32_t id) {
        return Statement{
            .span = {},
            .data = ObligationEvent{.action = action, .id = ObligationId{id}, .point = {}},
        };
    }

    std::vector<std::string> run() {
        std::vector<std::string> result;
        for (const VerifyError& error : verify(body, lowered_.env())) {
            result.push_back(error.message);
        }
        return result;
    }

    [[nodiscard]] bool reports(std::string_view needle) {
        for (const std::string& message : run()) {
            if (message.find(needle) != std::string::npos) {
                return true;
            }
        }
        return false;
    }

    Lowered lowered_;
    Body body;
};

}

TEST(Verify, AcceptsMinimalBody) {
    Hand hand;
    hand.block({}, Return{});
    EXPECT_TRUE(hand.run().empty());
}

TEST(Verify, RejectsUnterminatedBlock) {
    Hand hand;
    hand.block({}, Unterminated{});
    EXPECT_TRUE(hand.reports("not terminated"));
}

TEST(Verify, RejectsEdgeToMissingBlock) {
    Hand hand;
    hand.block({}, Goto{.target = BlockId{7}});
    EXPECT_TRUE(hand.reports("missing block"));
}

TEST(Verify, RejectsNonBoolBranch) {
    Hand hand;
    const LocalId number = hand.local(i32_type);
    const BlockId done = BlockId{1};
    hand.block({}, Branch{.condition = hand.copy(number), .then_block = done, .else_block = done});
    hand.block({}, Return{});
    EXPECT_TRUE(hand.reports("not bool"));
}

TEST(Verify, RejectsArrayRepeatCountMismatch) {
    Hand hand;
    const sema::TypeRef array = hand.body.types.array(i32_type, 4);
    const LocalId values = hand.local(array);
    hand.block(
        {hand.assign(
            values,
            ArrayRepeat{
                .value = hand.constant(ConstKind::Int, i32_type, 1),
                .type = array,
                .count = 3,
            }
        )},
        Return{}
    );
    EXPECT_TRUE(hand.reports("array repeat count"));
}

TEST(Verify, AcceptsArrayRepeatWithMatchingShape) {
    Hand hand;
    const sema::TypeRef array = hand.body.types.array(i32_type, 4);
    const LocalId values = hand.local(array);
    hand.block(
        {hand.assign(
            values,
            ArrayRepeat{
                .value = hand.constant(ConstKind::Int, i32_type, 1),
                .type = array,
                .count = 4,
            }
        )},
        Return{}
    );
    EXPECT_TRUE(hand.run().empty());
}

TEST(Verify, RejectsAssignmentTypeMismatch) {
    Hand hand;
    const LocalId number = hand.local(i32_type);
    hand.block(
        {hand.assign(number, Use{.operand = hand.constant(ConstKind::Bool, bool_type, 1)})},
        Return{}
    );
    EXPECT_TRUE(hand.reports("differs from the destination"));
}

TEST(Verify, RejectsDuplicateSwitchCases) {
    Hand hand;
    const LocalId number = hand.local(i32_type);
    const std::array<SwitchCase, 2> arms{
        SwitchCase{.value = 1, .target = BlockId{1}},
        SwitchCase{.value = 1, .target = BlockId{1}},
    };
    hand.block(
        {},
        Switch{
            .discriminant = hand.copy(number),
            .cases = hand.body.cases.add(arms),
            .otherwise = BlockId{1},
        }
    );
    hand.block({}, Return{});
    EXPECT_TRUE(hand.reports("duplicate case"));
}

TEST(Verify, RejectsMissingLocal) {
    Hand hand;
    const LocalId number = hand.local(i32_type);
    hand.block({hand.assign(number, Use{.operand = hand.copy(LocalId{40})})}, Return{});
    EXPECT_TRUE(hand.reports("missing local"));
}

TEST(Verify, RejectsCheckedOperationOnBool) {
    Hand hand;
    const LocalId flag = hand.local(bool_type);
    hand.block(
        {},
        Checked{
            .op = BinaryOp::Add,
            .lhs = hand.copy(flag),
            .rhs = hand.copy(flag),
            .dest = hand.place(flag),
            .target = BlockId{1},
            .trap = BlockId{2},
        }
    );
    hand.block({}, Return{});
    hand.block({}, Trap{.kind = TrapKind::Overflow});
    EXPECT_TRUE(hand.reports("non-integer"));
}

TEST(Verify, RejectsCheckedTrapEdgeToOrdinaryBlock) {
    Hand hand;
    const LocalId number = hand.local(i32_type);
    hand.block(
        {},
        Checked{
            .op = BinaryOp::Add,
            .lhs = hand.copy(number),
            .rhs = hand.copy(number),
            .dest = hand.place(number),
            .target = BlockId{1},
            .trap = BlockId{1},
        }
    );
    hand.block({}, Return{});
    EXPECT_TRUE(hand.reports("trap block"));
}

TEST(Verify, RejectsIndexWithoutUsizeLocal) {
    Hand hand;
    const LocalId number = hand.local(i32_type);
    const sema::TypeRef array = hand.body.types.array(i32_type, 4);
    const LocalId values = hand.local(array);
    const std::array<Projection, 1> projection{
        Projection{.kind = ProjectionKind::Index, .value = number.value, .type = i32_type},
    };
    const Place indexed{.local = values, .projections = hand.body.projections.add(projection)};
    hand.block(
        {Statement{
            .span = {},
            .data =
                Assign{
                    .dest = hand.place(number),
                    .value =
                        Use{.operand =
                                Operand{
                                    .kind = OperandKind::Copy,
                                    .place = indexed,
                                }}
                },
        }},
        Return{}
    );
    EXPECT_TRUE(hand.reports("usize local"));
}

TEST(Verify, RejectsUnreachableBlock) {
    Hand hand;
    hand.block({}, Return{});
    hand.block({}, Return{});
    EXPECT_TRUE(hand.reports("unreachable"));
}

TEST(Verify, RejectsReturnWithPendingObligation) {
    Hand hand;
    hand.body.obligations.push_back(Obligation{.kind = ObligationKind::Defer});
    hand.block({hand.event(ObligationAction::Register, 0)}, Return{});
    EXPECT_TRUE(hand.reports("pending cleanup"));
}

TEST(Verify, AcceptsRegisteredThenRunObligation) {
    Hand hand;
    hand.body.obligations.push_back(Obligation{.kind = ObligationKind::Defer});
    hand.block(
        {hand.event(ObligationAction::Register, 0), hand.event(ObligationAction::Run, 0)},
        Return{}
    );
    EXPECT_TRUE(hand.run().empty());
}

TEST(Verify, RejectsOutOfOrderDischarge) {
    Hand hand;
    hand.body.obligations.push_back(Obligation{.kind = ObligationKind::Defer});
    hand.body.obligations.push_back(Obligation{.kind = ObligationKind::Defer});
    hand.block(
        {hand.event(ObligationAction::Register, 0),
         hand.event(ObligationAction::Register, 1),
         hand.event(ObligationAction::Run, 0),
         hand.event(ObligationAction::Run, 1)},
        Return{}
    );
    EXPECT_TRUE(hand.reports("LIFO"));
}

TEST(Verify, RejectsDischargeOfPlainDefer) {
    Hand hand;
    hand.body.obligations.push_back(Obligation{.kind = ObligationKind::Defer});
    hand.block(
        {hand.event(ObligationAction::Register, 0), hand.event(ObligationAction::Discharge, 0)},
        Return{}
    );
    EXPECT_TRUE(hand.reports("plain defer"));
}

TEST(Verify, RejectsJoinWithDifferentObligations) {
    Hand hand;
    const LocalId flag = hand.local(bool_type);
    hand.body.obligations.push_back(Obligation{.kind = ObligationKind::ErrDefer});
    hand.block(
        {},
        Branch{.condition = hand.copy(flag), .then_block = BlockId{1}, .else_block = BlockId{2}}
    );
    hand.block({hand.event(ObligationAction::Register, 0)}, Goto{.target = BlockId{3}});
    hand.block({}, Goto{.target = BlockId{3}});
    hand.block({}, Return{});
    EXPECT_TRUE(hand.reports("join"));
}

TEST(Verify, RejectsCallWithWrongArgumentCount) {
    Hand hand;
    Lowered other("fn add(a: i32, b: i32) -> i32 { return a; }\nfn main() {}");
    const LocalId result = hand.local(i32_type);
    sema::DefId add;
    for (std::uint32_t i = 0; i < other.resolved.package.defs.size(); ++i) {
        const sema::Def& def = other.resolved.package.defs[sema::DefId{i}];
        if (other.interner.resolve(def.name) == "add" && def.kind == sema::DefKind::Fn) {
            add = sema::DefId{i};
        }
    }
    ASSERT_TRUE(add.valid());

    const std::array<Operand, 1> args{hand.constant(ConstKind::Int, i32_type, 1)};
    hand.block(
        {},
        Call{
            .callee = Callee{.def = add},
            .args = hand.body.operands.add(args),
            .dest = hand.place(result),
            .target = BlockId{1},
        }
    );
    hand.block({}, Return{});

    std::vector<std::string> messages;
    for (const VerifyError& error : verify(hand.body, other.env())) {
        messages.push_back(error.message);
    }
    ASSERT_FALSE(messages.empty());
    EXPECT_NE(messages[0].find("arguments"), std::string::npos);
}

TEST(Verify, LoweredProgramsAlwaysVerify) {
    const Lowered lowered(
        "fn f(a: i32, b: i32) -> i32 { var t = a; t += b; if t > 3 { return t; } return a; }"
    );
    expect_valid(lowered);
}

TEST(Verify, InterfaceMethodCallsOnGenericReceiversVerify) {
    const Lowered lowered(
        "module std.core.iter;\n"
        "interface Iterator<Item> { fn next(&mut self) -> Option<Item>; }\n"
        "fn total<I: Iterator<i32>>(source: I) -> i32 { var sum = 0; for x in source { sum += x; } "
        "return sum; }"
    );
    expect_valid(lowered);
}

}
