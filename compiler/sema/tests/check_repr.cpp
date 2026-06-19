#include <gtest/gtest.h>

#include <cstdint>
#include <string_view>

#include "check_fixture.hpp"

namespace mosaic::sema {

namespace {

const AdtInfo* struct_info(const Checked& checked, std::string_view name) {
    for (std::uint32_t index = 0; index < checked.resolved.package.defs.size(); ++index) {
        const DefId def{index};
        const Def& item = checked.resolved.package.defs[def];
        if (item.kind == DefKind::Struct && checked.interner.resolve(item.name) == name) {
            return checked.typed.adts.find(def);
        }
    }
    return nullptr;
}

}

TEST(ReprLayout, AcceptsPackedAndAlignedStructs) {
    const Checked checked(
        "@repr(C, packed) struct Packed { a: u8; b: u64; }\n"
        "@repr(C) @repr(packed) struct Split { a: u8; b: u64; }\n"
        "@repr(C, align(16)) struct Aligned { a: u8; b: u64; }\n"
        "@repr(C) @repr(align(8)) struct SplitAligned { a: u8; b: u64; }\n"
        "@repr(C, packed, align(4)) struct Mixed { a: u8; b: u64; }\n"
        "@repr(C, align(1)) struct Byte { a: u8; }\n"
    );
    expect_ok(checked);

    const AdtInfo* packed = struct_info(checked, "Packed");
    ASSERT_NE(packed, nullptr);
    EXPECT_TRUE(packed->repr_c);
    EXPECT_TRUE(packed->packed);
    EXPECT_EQ(packed->align, 0U);

    const AdtInfo* split = struct_info(checked, "Split");
    ASSERT_NE(split, nullptr);
    EXPECT_TRUE(split->repr_c);
    EXPECT_TRUE(split->packed);

    const AdtInfo* aligned = struct_info(checked, "Aligned");
    ASSERT_NE(aligned, nullptr);
    EXPECT_TRUE(aligned->repr_c);
    EXPECT_FALSE(aligned->packed);
    EXPECT_EQ(aligned->align, 16U);

    const AdtInfo* split_aligned = struct_info(checked, "SplitAligned");
    ASSERT_NE(split_aligned, nullptr);
    EXPECT_EQ(split_aligned->align, 8U);

    const AdtInfo* mixed = struct_info(checked, "Mixed");
    ASSERT_NE(mixed, nullptr);
    EXPECT_TRUE(mixed->packed);
    EXPECT_EQ(mixed->align, 4U);

    const AdtInfo* byte = struct_info(checked, "Byte");
    ASSERT_NE(byte, nullptr);
    EXPECT_EQ(byte->align, 1U);
}

TEST(ReprLayout, RejectsBadAlignValues) {
    expect_errors("@repr(C, align(0)) struct S { a: u8; }", {"E-TYPE-REPR"});
    expect_errors("@repr(C, align(3)) struct S { a: u8; }", {"E-TYPE-REPR"});
    expect_errors("@repr(C, align(24)) struct S { a: u8; }", {"E-TYPE-REPR"});
    expect_errors("@repr(C, align(-8)) struct S { a: u8; }", {"E-TYPE-REPR"});
    expect_errors("@repr(C, align(8.0)) struct S { a: u8; }", {"E-TYPE-REPR"});
    expect_errors("@repr(C, align(n)) struct S { a: u8; }", {"E-TYPE-REPR"});
    expect_errors("@repr(C, align(8, 16)) struct S { a: u8; }", {"E-TYPE-REPR"});
    expect_errors("@repr(C, align) struct S { a: u8; }", {"E-TYPE-REPR"});
}

TEST(ReprLayout, RejectsModifiersWithoutC) {
    expect_errors("@repr(packed) struct S { a: u8; }", {"E-TYPE-REPR"});
    expect_errors("@repr(align(16)) struct S { a: u8; }", {"E-TYPE-REPR"});
    expect_errors("@repr(union, packed) struct S { a: u8; }", {"E-TYPE-REPR"});
    expect_ok("struct S { a: u8; b: u64; }\n");
}

TEST(ReprLayout, RejectsDuplicateAndUnknownArguments) {
    expect_errors("@repr(C, packed, packed) struct S { a: u8; }", {"E-TYPE-REPR"});
    expect_errors("@repr(C) @repr(packed) @repr(packed) struct S { a: u8; }", {"E-TYPE-REPR"});
    expect_errors("@repr(C, align(8), align(8)) struct S { a: u8; }", {"E-TYPE-REPR"});
    expect_errors("@repr(C) @repr(align(8)) @repr(align(16)) struct S { a: u8; }", {"E-TYPE-REPR"});
    expect_errors("@repr(C, packing) struct S { a: u8; }", {"E-TYPE-REPR"});
}

TEST(ReprLayout, RejectsModifiersOnEnums) {
    expect_errors("@repr(packed) enum E { A }", {"E-TYPE-REPR"});
    expect_errors("@repr(align(16)) enum E { A }", {"E-TYPE-REPR"});
    expect_errors("@repr(u8, packed) enum E { A }", {"E-TYPE-REPR"});
}

}
