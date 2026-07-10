#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

TEST(Attributes, UnknownItemAttributeIsRejected) {
    expect_errors("@must_ues fn f() {}", {"E-TYPE-ATTR"});
}

TEST(Attributes, FunctionAttributesAreAccepted) {
    expect_ok("@noinline @used @must_use @checkfree fn f() -> i32 { return 1; }");
    expect_ok("@noinline @deprecated(\"old\") fn f() {}");
}

TEST(Attributes, InlineIsRejected) {
    expect_errors("@inline fn f() {}", {"E-TYPE-ATTR"});
}

TEST(Attributes, NoInlineNeedsABody) {
    expect_errors("@noinline\nextern \"C\" fn f();", {"E-TYPE-ATTR"});
}

TEST(Attributes, UsedNeedsABody) {
    expect_errors("@used\nextern \"C\" fn f();", {"E-TYPE-ATTR"});
}

TEST(Attributes, DeprecatedTypeAndConstantWarn) {
    const Checked checked(
        "@deprecated(\"use New\")\n"
        "struct Old { x: i32; }\n"
        "@deprecated(\"use LIMIT\")\n"
        "const N: i32 = 1;\n"
        "fn f() -> i32 { let value: Old = Old { x: 1 }; return value.x + N; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED", "W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedFieldReadWarns) {
    const Checked checked(
        "struct Reading { @deprecated(\"use second\") first: i32; second: i32; }\n"
        "fn f(r: Reading) -> i32 { return r.first; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedFieldPatternWarns) {
    const Checked checked(
        "struct Reading { @deprecated(\"use second\") first: i32; second: i32; }\n"
        "fn f(r: Reading) -> i32 { let Reading { first, .. } = r; return first; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, FreshFieldPatternStaysSilent) {
    const Checked checked(
        "struct Reading { @deprecated(\"use second\") first: i32; second: i32; }\n"
        "fn f(r: Reading) -> i32 { let Reading { second, .. } = r; return second; }\n"
    );
    EXPECT_TRUE(checked.warnings().empty());
}

TEST(Attributes, DeprecatedFieldInitializerWarns) {
    const Checked checked(
        "struct Reading { @deprecated(\"use second\") first: i32; second: i32; }\n"
        "fn f() -> Reading { return Reading { first: 1, second: 2 }; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedFieldSelfAccessWarns) {
    const Checked checked(
        "struct Reading {\n"
        "    @deprecated(\"use second\") first: i32;\n"
        "    second: i32;\n"
        "    fn read(&self) -> i32 { return self.first; }\n"
        "}\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedTupleVariantConstructionWarns) {
    const Checked checked(
        "enum Mode { @deprecated(\"use New\") Old(i32), New }\n"
        "fn f() -> Mode { return Mode.Old(1); }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedUnitVariantValueWarns) {
    const Checked checked(
        "enum Mode { @deprecated(\"use New\") Old, New }\n"
        "fn f() -> Mode { return Mode.Old; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedStructVariantConstructionWarns) {
    const Checked checked(
        "enum Mode { @deprecated(\"use New\") Old { value: i32 }, New }\n"
        "fn f() -> Mode { return Mode.Old { value: 1 }; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedStructVariantPatternWarns) {
    const Checked checked(
        "enum Mode { @deprecated(\"use New\") Old { value: i32 }, New }\n"
        "fn f(m: Mode) -> i32 { return match m { Mode.Old { value } => value, Mode.New => 0 }; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedVariantPatternWarns) {
    const Checked checked(
        "enum Mode { @deprecated(\"use New\") Old, New }\n"
        "fn f(m: Mode) -> i32 { return match m { Mode.Old => 1, Mode.New => 2 }; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, NonDeprecatedMembersStaySilent) {
    const Checked checked(
        "struct Reading { x: i32; @deprecated(\"old\") y: i32; }\n"
        "enum Mode { Old, New }\n"
        "fn f(r: Reading, m: Mode) -> i32 { return match m { Mode.Old => r.x, Mode.New => 0 }; }\n"
    );
    EXPECT_TRUE(checked.warnings().empty());
}

TEST(Attributes, DeprecatedMemberDeclarationIsSilent) {
    const Checked checked(
        "struct Reading { @deprecated(\"old\") x: i32; }\n"
        "enum Mode { @deprecated(\"old\") Old, New }\n"
        "fn f() {}\n"
    );
    EXPECT_TRUE(checked.warnings().empty());
}

TEST(Attributes, DeprecatedFieldNeedsOneString) {
    expect_errors("struct Reading { @deprecated x: i32; }", {"E-TYPE-ATTR"});
    expect_errors("struct Reading { @deprecated(1) x: i32; }", {"E-TYPE-ATTR"});
    expect_errors("struct Reading { @deprecated(\"a\", \"b\") x: i32; }", {"E-TYPE-ATTR"});
}

TEST(Attributes, DeprecatedVariantNeedsOneString) {
    expect_errors("enum Mode { @deprecated Old, New }", {"E-TYPE-ATTR"});
    expect_errors("enum Mode { @deprecated(1) Old, New }", {"E-TYPE-ATTR"});
    expect_errors("enum Mode { @deprecated(\"a\", \"b\") Old, New }", {"E-TYPE-ATTR"});
}

TEST(Attributes, UnknownMemberAttributeIsRejected) {
    expect_errors("struct Reading { @must_use x: i32; }", {"E-TYPE-ATTR"});
    expect_errors("enum Mode { @must_use Old, New }", {"E-TYPE-ATTR"});
}

}
