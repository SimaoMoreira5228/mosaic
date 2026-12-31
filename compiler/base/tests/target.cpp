#include <gtest/gtest.h>

#include "target.hpp"

namespace mosaic::base {

TEST(Target, ParsesCommonLinuxTriples) {
    const auto musl = Target::parse("x86_64-linux-musl");
    ASSERT_TRUE(musl.has_value());
    EXPECT_EQ(musl->arch, TargetArch::X86_64);
    EXPECT_EQ(musl->os, TargetOs::Linux);
    EXPECT_EQ(musl->libc, TargetLibc::Musl);
    EXPECT_FALSE(musl->min_version.has_value());
    EXPECT_EQ(musl->clang_triple(), "x86_64-unknown-linux-musl");
    EXPECT_EQ(musl->name(), "x86_64-linux-musl");

    const auto glibc = Target::parse("aarch64-linux-gnu.2.17");
    ASSERT_TRUE(glibc.has_value());
    EXPECT_EQ(glibc->arch, TargetArch::AArch64);
    EXPECT_EQ(glibc->libc, TargetLibc::Glibc);
    ASSERT_TRUE(glibc->min_version.has_value());
    EXPECT_EQ(glibc->min_version->text(), "2.17");
    EXPECT_EQ(glibc->clang_triple(), "aarch64-unknown-linux-gnu");
    EXPECT_EQ(glibc->name(), "aarch64-linux-gnu.2.17");

    const auto vendor = Target::parse("x86_64-unknown-linux-gnu");
    ASSERT_TRUE(vendor.has_value());
    EXPECT_EQ(vendor->libc, TargetLibc::Glibc);
    EXPECT_EQ(vendor->clang_triple(), "x86_64-unknown-linux-gnu");
}

TEST(Target, ParsesWindowsAndDarwinTriples) {
    const auto mingw = Target::parse("x86_64-pc-windows-gnu");
    ASSERT_TRUE(mingw.has_value());
    EXPECT_EQ(mingw->os, TargetOs::Windows);
    EXPECT_EQ(mingw->libc, TargetLibc::Mingw);
    EXPECT_EQ(mingw->clang_triple(), "x86_64-w64-windows-gnu");
    EXPECT_EQ(mingw->name(), "x86_64-windows-gnu");

    const auto aarch64_mingw = Target::parse("aarch64-pc-windows-gnu");
    ASSERT_TRUE(aarch64_mingw.has_value());
    EXPECT_EQ(aarch64_mingw->libc, TargetLibc::Mingw);
    EXPECT_EQ(aarch64_mingw->clang_triple(), "aarch64-w64-windows-gnu");
    EXPECT_EQ(aarch64_mingw->name(), "aarch64-windows-gnu");

    const auto msvc = Target::parse("x86_64-windows-msvc");
    ASSERT_TRUE(msvc.has_value());
    EXPECT_EQ(msvc->libc, TargetLibc::Msvc);
    EXPECT_EQ(msvc->clang_triple(), "x86_64-pc-windows-msvc");

    const auto mac = Target::parse("aarch64-apple-darwin.13.0");
    ASSERT_TRUE(mac.has_value());
    EXPECT_EQ(mac->os, TargetOs::Darwin);
    EXPECT_EQ(mac->libc, TargetLibc::None);
    ASSERT_TRUE(mac->min_version.has_value());
    EXPECT_EQ(mac->min_version->text(), "13.0");
    EXPECT_EQ(mac->clang_triple(), "aarch64-apple-darwin");
    EXPECT_EQ(mac->name(), "aarch64-darwin.13.0");
}

TEST(Target, RejectsUnknownOrMalformedTargets) {
    EXPECT_FALSE(Target::parse("").has_value());
    EXPECT_FALSE(Target::parse("mystery-linux-gnu").has_value());
    EXPECT_FALSE(Target::parse("x86_64-linux-gnu.2.17.1.4").has_value());
    EXPECT_FALSE(Target::parse("x86_64-linux-gnu.2.17-musl").has_value());
    EXPECT_FALSE(Target::parse("x86_64").has_value());
}

}
