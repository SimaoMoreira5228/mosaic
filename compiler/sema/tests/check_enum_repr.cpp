#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "check_fixture.hpp"

namespace mosaic::sema {

namespace {

const AdtInfo* enum_info(const Checked& checked, std::string_view name) {
    for (std::uint32_t index = 0; index < checked.resolved.package.defs.size(); ++index) {
        const DefId def{index};
        const Def& item = checked.resolved.package.defs[def];
        if (item.kind == DefKind::Enum && checked.interner.resolve(item.name) == name) {
            return checked.typed.adts.find(def);
        }
    }
    return nullptr;
}

std::string enum_with_variants(std::string_view repr, std::size_t count) {
    std::string text = "@repr(";
    text += repr;
    text += ")\nenum E {\n";
    for (std::size_t index = 0; index < count; ++index) {
        text += "    V";
        text += std::to_string(index);
        text += ",\n";
    }
    text += "}\n";
    return text;
}

}

TEST(EnumRepr, AcceptsEveryIntegerRepresentation) {
    for (const std::string_view repr : {"u8", "u16", "u32", "u64", "i8", "i16", "i32", "i64"}) {
        std::string text = "@repr(";
        text += repr;
        text += ")\nenum E { A, B }\nfn take(value: E) -> E { return value; }\n";
        expect_ok(text);
    }
}

TEST(EnumRepr, DefaultsToI32) {
    const Checked checked("enum E { A, B }\n");
    expect_ok(checked);

    const AdtInfo* info = enum_info(checked, "E");
    ASSERT_NE(info, nullptr);
    EXPECT_EQ(info->tag, TypeKind::I32);
    EXPECT_FALSE(info->tag_set);
}

TEST(EnumRepr, StoresTheDeclaredTag) {
    const Checked checked("@repr(u8)\nenum Narrow { A, B }\n@repr(i64)\nenum Wide { A, B }\n");
    expect_ok(checked);

    const AdtInfo* narrow = enum_info(checked, "Narrow");
    const AdtInfo* wide = enum_info(checked, "Wide");
    ASSERT_NE(narrow, nullptr);
    ASSERT_NE(wide, nullptr);
    EXPECT_EQ(narrow->tag, TypeKind::U8);
    EXPECT_TRUE(narrow->tag_set);
    EXPECT_EQ(wide->tag, TypeKind::I64);
    EXPECT_TRUE(wide->tag_set);
}

TEST(EnumRepr, RejectsCEnumWidth) {
    expect_errors("@repr(C)\nenum E { A }", {"E-TYPE-REPR"});
}

TEST(EnumRepr, RejectsMalformedAndDuplicateTags) {
    expect_errors("@repr()\nenum E { A }", {"E-TYPE-REPR"});
    expect_errors("@repr(u8, u16)\nenum E { A }", {"E-TYPE-REPR"});
    expect_errors("@repr(usize)\nenum E { A }", {"E-TYPE-REPR"});
    expect_errors("@repr(u8) @repr(u16)\nenum E { A }", {"E-TYPE-REPR"});
}

TEST(EnumRepr, RejectsATagTooSmallForTheVariantCount) {
    expect_ok(enum_with_variants("i8", 128));
    expect_errors(enum_with_variants("i8", 129), {"E-TYPE-REPR"});
    expect_ok(enum_with_variants("u8", 256));
    expect_errors(enum_with_variants("u8", 257), {"E-TYPE-REPR"});
}

}
