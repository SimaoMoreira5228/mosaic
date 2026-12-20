#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include "own_fixture.hpp"

namespace mosaic::own {

namespace {

std::vector<DropMode> drop_modes(const Program& program, std::string_view function) {
    std::vector<DropMode> modes;
    const mir::Body* body = program.find(function);
    if (body == nullptr) {
        return modes;
    }

    base::Diagnostics diagnostics;
    Analyzer analyzer(program.env(), diagnostics);
    static_cast<void>(analyzer.run(*body));

    for (const DropMode mode : analyzer.facts().drops) {
        if (mode != DropMode::Unreached) {
            modes.push_back(mode);
        }
    }
    return modes;
}

}

TEST(Ownership, UseAfterMoveIsRejected) {
    const Program program("fn f() { var a = Buffer.allocate(1); var b = move(a); a.read(); }");
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("f"), "E-MOVE-USE"));
}

TEST(Ownership, ReinitializationRestoresUse) {
    const Program program(
        "fn f() { var a = Buffer.allocate(1); consume(move(a)); a = Buffer.allocate(2); a.read(); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("f").empty());
}

TEST(Ownership, MaybeMovedAfterJoinIsRejected) {
    const Program program(
        "fn f(flag: bool) { var a = Buffer.allocate(1); if flag { consume(move(a)); } a.read(); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("f"), "E-MOVE-USE"));
}

TEST(Ownership, MoveInsideLoopReachesTheNextIteration) {
    const Program program(
        "fn f() { var a = Buffer.allocate(1); while pick() { consume(move(a)); } }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("f"), "E-MOVE-USE"));
}

TEST(Ownership, FreshValuePerIterationIsAccepted) {
    const Program program(
        "fn f() { while pick() { var a = Buffer.allocate(1); consume(move(a)); } }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("f").empty());
}

TEST(Ownership, PartialMovesAreFieldSensitive) {
    const Program program(
        "fn ok() { var p = Pair { left: Buffer.allocate(1), right: Buffer.allocate(2) };"
        " consume(move(p.left)); p.right.read(); }"
        "fn bad() { var p = Pair { left: Buffer.allocate(1), right: Buffer.allocate(2) };"
        " consume(move(p.left)); let whole = move(p); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("ok").empty());
    EXPECT_TRUE(has_code(program.codes("bad"), "E-MOVE-USE"));
}

TEST(Ownership, PartialMoveOutOfWholeCleanupValueIsRejected) {
    const Program program(
        "fn f() { var g = Guarded { left: Buffer.allocate(1), right: Buffer.allocate(2) };"
        " consume(move(g.left)); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("f"), "E-MOVE-PARTIAL-DROP"));
}

TEST(Ownership, PartialMoveOutOfDropGlueIsRejectedAtTheMove) {
    const Program program(
        "struct Owned { n: i32; pub fn drop(&mut self) {} }"
        "struct Holder { first: Owned; second: Owned; }"
        "fn take_owned(o: Owned);"
        "fn ok(h: Holder) { let Holder { first, second } = h; take_owned(first); "
        "take_owned(second); }"
        "fn bad(h: Holder) { take_owned(h.first); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("ok").empty());
    EXPECT_TRUE(has_code(program.codes("bad"), "E-MOVE-PARTIAL-DROP"));

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 1U);
    EXPECT_EQ(outcome.invalid, 0U);
}

TEST(Ownership, BorrowedTemporaryLivesUntilItsScopeEnds) {
    const Program program(
        "struct Guard { n: i32; pub fn drop(&mut self) {} }"
        "fn f() -> i32 { let r = &Guard { n: 1 }; return r.n; }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("f").empty());

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 0U);
    EXPECT_EQ(outcome.invalid, 0U);
}

TEST(Ownership, BorrowedTemporaryConflictsWithMutation) {
    const Program program(
        "struct Guard { n: i32; pub fn drop(&mut self) {} }"
        "fn bad() { let r = &mut Guard { n: 1 }; let s = &*r; *r = Guard { n: 2 };"
        " let x = s.n; }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("bad"), "E-BORROW-CONFLICT"));
}

TEST(Ownership, BorrowedLinearTemporaryIsUnconsumed) {
    const Program program(
        "fn bad() { let r = &Ticket.issue(); }"
        "fn escaping() -> &Ticket { let r = &Ticket.issue(); return r; }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("bad"), "E-OWN-UNCONSUMED"));
    EXPECT_TRUE(has_code(program.codes("escaping"), "E-BORROW-ESCAPE"));
}

TEST(Ownership, SharedAndExclusiveBorrowsConflict) {
    const Program program(
        "fn bad() { var c = Buffer.allocate(1); let view = &c; let w = &mut c; view.read(); }"
        "fn ok() { var c = Buffer.allocate(1); let view = &c; view.read();"
        " let w = &mut c; w.write(\"x\"); }"
        "fn shared() { var c = Buffer.allocate(1); let a = &c; let b = &c; a.read(); b.read(); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("bad"), "E-BORROW-CONFLICT"));
    EXPECT_TRUE(program.codes("ok").empty());
    EXPECT_TRUE(program.codes("shared").empty());
}

TEST(Ownership, MovingAnArgumentWhileAnotherArgumentBorrowsItConflicts) {
    const Program program(
        "struct T { id: i32; pub fn drop(&mut self) {} }"
        "fn first(value: T, pointer: &mut T) {}"
        "fn second(pointer: &mut T, value: T) {}"
        "fn moved_first() { var value = T { id: 1 }; first(value, &mut value); }"
        "fn moved_second() { var value = T { id: 1 }; second(&mut value, value); }"
        "fn ok() { var value = T { id: 1 }; let fresh = T { id: 2 };"
        " first(fresh, &mut value); }"
        "struct Node { next: raw<u8>; }"
        "extend Node { fn link(&mut self, next: raw<u8>) { self.next = next; }"
        " fn advance(&mut self) { self.link(self.next); } }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("moved_first"), "E-BORROW-CONFLICT"));
    EXPECT_TRUE(has_code(program.codes("moved_second"), "E-BORROW-CONFLICT"));
    EXPECT_TRUE(program.codes("ok").empty());
    EXPECT_TRUE(program.codes("advance").empty());

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 2U);
    EXPECT_EQ(outcome.invalid, 0U);
}

TEST(Ownership, ReceiverBorrowIsReservedUntilTheCall) {
    const Program program(
        "fn ok() { var b = Buffer.allocate(1); b.grow(b.read()); }"
        "fn bad() { var b = Buffer.allocate(1); let v = &b; b.grow(v.read()); v.read(); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("ok").empty());
    EXPECT_TRUE(has_code(program.codes("bad"), "E-BORROW-CONFLICT"));
}

TEST(Ownership, MethodViewDoesNotCarryExtraBorrowedArgument) {
    const Program program(
        "struct Bag { items: u64[4]; }"
        "extend Bag {"
        " fn pick(&self, key: &u64) -> &u64 { return &self.items[*key as usize]; }"
        " fn find(&self, key: u64) -> &u64 { let probe = key; return self.pick(&probe); }"
        " fn peek(&self, key: &u64) -> &u64 { return key; }"
        "}"
        "fn ok_find(bag: &Bag) -> &u64 { return bag.find(1); }"
        "fn bad_find() -> &u64 { let bag = Bag { items: [0, 0, 0, 0] }; return bag.find(1); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("find").empty());
    EXPECT_TRUE(program.codes("ok_find").empty());
    EXPECT_TRUE(has_code(program.codes("peek"), "E-BORROW-ESCAPE"));
    EXPECT_TRUE(has_code(program.codes("bad_find"), "E-BORROW-ESCAPE"));
}

TEST(Ownership, FreeFunctionSingleViewCarriesTheParameterLoan) {
    const Program program(
        "fn first(value: &u64) -> &u64 { return value; }"
        "fn carry() { var n = 1; let view = first(&n); n = 2; print(*view); }"
        "fn escape() -> &u64 { var n = 1; return first(&n); }"
        "fn pass_through(value: &u64) -> &u64 { return first(value); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("first").empty());
    EXPECT_TRUE(program.codes("pass_through").empty());
    EXPECT_TRUE(has_code(program.codes("carry"), "E-BORROW-CONFLICT"));
    EXPECT_TRUE(has_code(program.codes("escape"), "E-BORROW-ESCAPE"));
}

TEST(Ownership, AggregateViewCarriesEveryBorrowedArgument) {
    const Program program(
        "struct Views { a: &u64; b: &u64; }"
        "fn make(a: &u64, b: &u64) -> Views { return Views { a: a, b: b }; }"
        "fn escape() -> Views { var x = 1; var y = 2; return make(&x, &y); }"
        "fn conflict() { var x = 1; var y = 2; let views = make(&x, &y);"
        " x = 3; y = 4; print(*views.a + *views.b); }"
        "fn ok(a: &u64, b: &u64) -> u64 { let views = make(a, b);"
        " return *views.a + *views.b; }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("make").empty());
    EXPECT_TRUE(program.codes("ok").empty());
    EXPECT_TRUE(has_code(program.codes("escape"), "E-BORROW-ESCAPE"));
    EXPECT_TRUE(has_code(program.codes("conflict"), "E-BORROW-CONFLICT"));
}

TEST(Ownership, MethodViewOfNamedAggregateDoesNotBorrowExtraParameter) {
    const Program program(
        "struct Bag { items: u64[4]; }"
        "struct View { value: &u64; }"
        "extend Bag {"
        " fn wrap_bad(&self, key: &u64) -> View { return View { value: key }; }"
        " fn wrap_ok(&self, key: &u64) -> View {"
        "  return View { value: &self.items[*key as usize] }; }"
        "}"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("wrap_ok").empty());
    EXPECT_TRUE(has_code(program.codes("wrap_bad"), "E-BORROW-ESCAPE"));
}

TEST(Ownership, GenericReturnStillCarriesEveryArgumentLoan) {
    const Program program(
        "struct Bag { items: u64[4]; }"
        "extend Bag { fn pass<T>(&self, other: T) -> T { return other; } }"
        "fn escape() -> &u64 { let bag = Bag { items: [0, 0, 0, 0] };"
        " var local = 1; return bag.pass(&local); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("pass").empty());
    EXPECT_TRUE(has_code(program.codes("escape"), "E-BORROW-ESCAPE"));
}

TEST(Ownership, MovingOrAssigningABorrowedPlaceConflicts) {
    const Program program(
        "fn moved() { var c = Buffer.allocate(1); let v = &c; consume(move(c)); v.read(); }"
        "fn assigned() { var n = 1; let v = &n; n = 2; let s = *v; }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("moved"), "E-BORROW-CONFLICT"));
    EXPECT_TRUE(has_code(program.codes("assigned"), "E-BORROW-CONFLICT"));
}

TEST(Ownership, DisjointFieldBorrowsAreAccepted) {
    const Program program(
        "fn f() { var p = Pair { left: Buffer.allocate(1), right: Buffer.allocate(2) };"
        " let a = &mut p.left; let b = &mut p.right; a.write(\"l\"); b.write(\"r\"); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("f").empty());
}

TEST(Ownership, ReturningALocalBorrowEscapes) {
    const Program program(
        "fn bad() -> &i32 { var n = 3; return &n; }"
        "fn through_call() -> &usize { var b = Buffer.allocate(1); return &b.size; }"
        "fn ok(b: &Buffer) -> &usize { return &b.size; }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("bad"), "E-BORROW-ESCAPE"));
    EXPECT_TRUE(has_code(program.codes("through_call"), "E-BORROW-ESCAPE"));
    EXPECT_TRUE(program.codes("ok").empty());
}

TEST(Ownership, PlainDeferPinsItsPlace) {
    const Program program(
        "fn bad() { var d = Buffer.allocate(1); defer d.deinit(); consume(move(d)); }"
        "fn ok() { var d = Buffer.allocate(1); defer d.deinit(); d.read(); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("bad"), "E-CLEANUP-PENDING-MOVE"));
    EXPECT_TRUE(program.codes("ok").empty());
}

TEST(Ownership, ErrdeferIsDischargedByTheSuccessPathMove) {
    const Program program(
        "fn build() -> Result<Buffer, Failure> {"
        " var d = Buffer.allocate(1); errdefer d.deinit(); try setup(&mut d); return Ok(move(d)); }"
        "fn early() -> Result<void, Failure> {"
        " var d = Buffer.allocate(1); errdefer d.deinit(); consume(move(d)); try setup(&mut d);"
        " return Ok(); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("build").empty());
    EXPECT_FALSE(program.codes("early").empty());
}

TEST(Ownership, GuardedArmsDoNotMoveBeforeTheGuardPasses) {
    const Program program(
        "enum Message { Text(string), Quit }"
        "fn f(m: Message) -> i64 { return match m {"
        " Message.Text(t) if pick() => 1, Message.Text(t) => 2, Message.Quit => 0 }; }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("f").empty());
}

TEST(Ownership, DropIfAvailableIsResolvedAgainstMovedness) {
    const Program program(
        "fn kept() { var g = Guarded { left: Buffer.allocate(1), right: Buffer.allocate(2) }; }"
        "fn gone() { var g = Guarded { left: Buffer.allocate(1), right: Buffer.allocate(2) };"
        " let other = move(g); }"
        "fn maybe(flag: bool) { var g = Guarded { left: Buffer.allocate(1),"
        " right: Buffer.allocate(2) }; if flag { let other = move(g); } }"
    );
    ASSERT_TRUE(program.ready);

    const std::vector<DropMode> kept = drop_modes(program, "kept");
    ASSERT_EQ(kept.size(), 1U);
    EXPECT_EQ(kept[0], DropMode::Always);

    const std::vector<DropMode> moved = drop_modes(program, "gone");
    EXPECT_NE(std::ranges::find(moved, DropMode::Never), moved.end());
    EXPECT_NE(std::ranges::find(moved, DropMode::Always), moved.end());

    const std::vector<DropMode> maybe = drop_modes(program, "maybe");
    ASSERT_FALSE(maybe.empty());
    EXPECT_NE(std::ranges::find(maybe, DropMode::Dynamic), maybe.end());
}

TEST(Ownership, PackageCheckReportsRejectedBodies) {
    const Program program(
        "fn good() { var a = Buffer.allocate(1); a.read(); }"
        "fn bad() { var a = Buffer.allocate(1); var b = move(a); a.read(); }"
    );
    ASSERT_TRUE(program.ready);

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 1U);
    EXPECT_EQ(outcome.invalid, 0U);
    EXPECT_TRUE(diagnostics.has_errors());
}

TEST(Ownership, ObligationsMustAgreeAtJoins) {
    const Program program("fn f() {}");
    ASSERT_TRUE(program.ready);

    mir::Body body(sema::TypeTable::overlay(program.typed.types));
    body.locals.push_back(
        mir::LocalDecl{
            .type = sema::TypeTable::primitive(sema::TypeKind::Void),
            .kind = mir::LocalKind::Return,
        }
    );
    body.obligations.push_back(mir::Obligation{.kind = mir::ObligationKind::Defer});
    body.constants.push_back(
        mir::Constant{
            .kind = mir::ConstKind::Bool,
            .type = sema::TypeTable::primitive(sema::TypeKind::Bool)
        }
    );

    const std::array<mir::Statement, 1> registration{
        mir::Statement{
            .span = {},
            .data = mir::ObligationEvent{
                .action = mir::ObligationAction::Register,
                .id = mir::ObligationId{0},
                .point = {},
            },
        },
    };
    const auto at = [](std::uint32_t id) {
        return mir::BlockId{id};
    };

    body.blocks.push_back(
        mir::BasicBlock{
            .statements = {},
            .terminator = mir::Terminator{
                .span = {},
                .data = mir::Branch{
                    .condition =
                        mir::Operand{
                            .kind = mir::OperandKind::Constant,
                            .place = {},
                            .constant = mir::ConstId{0}
                        },
                    .then_block = at(1),
                    .else_block = at(2),
                },
            },
        }
    );
    body.blocks.push_back(
        mir::BasicBlock{
            .statements = body.statements.add(registration),
            .terminator = mir::Terminator{.span = {}, .data = mir::Goto{.target = at(3)}},
        }
    );
    body.blocks.push_back(
        mir::BasicBlock{
            .statements = {},
            .terminator = mir::Terminator{.span = {}, .data = mir::Goto{.target = at(3)}},
        }
    );
    body.blocks.push_back(
        mir::BasicBlock{
            .statements = {},
            .terminator = mir::Terminator{.span = {}, .data = mir::Return{}},
        }
    );

    base::Diagnostics diagnostics;
    Analyzer analyzer(program.env(), diagnostics);
    EXPECT_FALSE(analyzer.run(body));
    ASSERT_FALSE(diagnostics.all().empty());
    EXPECT_EQ(diagnostics.all()[0].code, code::cleanup_join);
}

TEST(Ownership, TryConversionMovesTheErrorPayload) {
    const Program program(
        "enum Low { Bad }\n"
        "enum High { Wrapped(Low) }\n"
        "extend High : From<Low> { static fn from(e: Low) -> High { return High.Wrapped(e); } }\n"
        "fn read() -> Result<u8, Low>;\n"
        "fn run() -> Result<u8, High> { let v = try read(); return Ok(v); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("run").empty());

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 0U);
    EXPECT_EQ(outcome.invalid, 0U);
}

TEST(Ownership, DistinctTypesInheritMoveSemantics) {
    const Program program(
        "distinct type Owned = Buffer;\n"
        "fn take(o: Owned);\n"
        "fn twice(o: Owned) { take(o); take(o); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("twice"), "E-MOVE-USE"));
}

TEST(Ownership, DistinctScalarsStayCopy) {
    const Program program(
        "distinct type Slot = u32;\n"
        "fn take(s: Slot);\n"
        "fn twice(s: Slot) { take(s); take(s); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("twice").empty());
}

TEST(Ownership, StringViewsMaySliceThroughReferences) {
    const Program program(
        "fn tail(s: &string_view) -> string_view { return s[1:]; }\n"
        "fn both(s: &string_view) -> string_view { return tail(s)[0:1]; }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("tail").empty());
    EXPECT_TRUE(program.codes("both").empty());

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 0U);
    EXPECT_EQ(outcome.invalid, 0U);
}

TEST(Ownership, StringViewsOwnNothingTheyPointTo) {
    const Program program("fn first(s: string_view) -> string_view { return s[:1]; }");
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("first").empty());
}

TEST(Ownership, ReferenceToBlockLocalMayNotOutliveItsBlock) {
    const Program program(
        "fn f(base: &Buffer) -> usize { var chosen = base;"
        " { let inner = Buffer.allocate(1); chosen = &inner; } return chosen.read(); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("f"), "E-BORROW-CONFLICT"));
}

TEST(Ownership, ReferenceToBlockLocalMayDieWithItsBlock) {
    const Program program(
        "fn f() -> usize { var total = 0;"
        " { let inner = Buffer.allocate(1); let view = &inner; total = view.read(); }"
        " return total; }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("f").empty());
}

TEST(Ownership, ReferenceToBlockLocalMayNotLeaveThroughBreak) {
    const Program program(
        "fn f(base: &Buffer) -> usize { var chosen = base;"
        " while pick() { let inner = Buffer.allocate(1); chosen = &inner; break; }"
        " return chosen.read(); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("f"), "E-BORROW-CONFLICT"));
}

TEST(Ownership, ReborrowThroughAReferenceOutlivesTheReferenceLocal) {
    const Program program(
        "fn f(base: &Buffer) -> usize { var chosen = base;"
        " { let inner = base; chosen = &*inner; } return chosen.read(); }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("f").empty());
}

TEST(Ownership, CopyViewStructSurvivesSliceGetThroughReference) {
    const Program program(
        "@derive(Copy) struct Token { text: string_view; }"
        "extend<T> slice<T> { fn at(&self, index: usize) -> Option<&T> { return "
        "Some(&self[index]); } }"
        "fn token_at(tokens: slice<Token>, position: usize) -> Option<Token> {"
        " return match tokens.at(position) {"
        " Some(token) => Some(*token),"
        " None => None,"
        " };"
        "}"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("token_at").empty());

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 0U);
    EXPECT_EQ(outcome.invalid, 0U);
}

TEST(Ownership, LocalWrapperWithGenericFieldKeepsViewLoans) {
    const Program program(
        "struct Scanner<A> { source: string_view; spare: A; }"
        "extend<A> Scanner<A> {"
        " fn word(&self) -> Option<string_view> { return Some(self.source); }"
        "}"
        "fn first_word<A>(source: string_view, spare: A) -> Option<string_view> {"
        " let scanner = Scanner { source: source, spare: spare };"
        " return scanner.word();"
        "}"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("first_word").empty());

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 0U);
    EXPECT_EQ(outcome.invalid, 0U);
}

TEST(Ownership, LocalWrapperThroughGenericViewBoundStillEscapes) {
    const Program program(
        "interface Viewing { fn text(&self) -> string_view; }"
        "struct Probe<A: Viewing> { source: string_view; spare: A; }"
        "extend<A: Viewing> Probe<A> {"
        " fn view(&self) -> string_view { return self.spare.text(); }"
        "}"
        "fn escape<A: Viewing>(source: string_view, spare: A) -> string_view {"
        " let local = Probe { source: source, spare: spare };"
        " return local.view();"
        "}"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("escape"), "E-BORROW-ESCAPE"));
}

TEST(Ownership, LocalScalarWrapperCannotEscapeFieldReferenceThroughView) {
    const Program program(
        "struct Cell { value: i32; }"
        "extend Cell { fn get(&self) -> Option<&i32> { return Some(&self.value); } }"
        "fn escape() -> Option<&i32> {"
        " let cell = Cell { value: 1 };"
        " return cell.get();"
        "}"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("escape"), "E-BORROW-ESCAPE"));
}

TEST(Ownership, DefaultBindingThroughOptionReferenceBorrowsWithoutMoving) {
    const Program program(
        "struct Name { size: usize; pub fn drop(&mut self) {} }"
        "enum Value { Text(Name), Number(i64) }"
        "fn length_of(value: Option<&Value>) -> usize {"
        " return match value {"
        " Some(Value.Text(name)) => name.size,"
        " _ => 0,"
        " };"
        "}"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("length_of").empty());

    base::Diagnostics diagnostics;
    const Outcome outcome =
        check(program.mir, program.env(), diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.rejected, 0U);
    EXPECT_EQ(outcome.invalid, 0U);
}

}
