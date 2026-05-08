#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

TEST(Bitfield, AcceptsWellFormedAttributes) {
    expect_ok(
        "struct bits {}\n"
        "@bitfield(0, 3, 0)\n"
        "fn get_flags(p: raw<bits>) -> u64;\n"
        "@bitfield(3, 5, 1)\n"
        "fn set_delta(p: raw<bits>, value: u64);\n"
    );
}

TEST(Bitfield, RejectsMalformedArguments) {
    expect_errors("@bitfield(0, 3) fn f(p: raw<i32>) -> u64;", {"E-BITFIELD"});
    expect_errors("@bitfield(0, 3, 0, 1) fn f(p: raw<i32>) -> u64;", {"E-BITFIELD"});
    expect_errors("@bitfield(0, 0, 0) fn f(p: raw<i32>) -> u64;", {"E-BITFIELD"});
    expect_errors("@bitfield(0, 65, 0) fn f(p: raw<i32>) -> u64;", {"E-BITFIELD"});
    expect_errors("@bitfield(0, 3, 2) fn f(p: raw<i32>) -> u64;", {"E-BITFIELD"});
    expect_errors("@bitfield(-1, 3, 0) fn f(p: raw<i32>) -> u64;", {"E-BITFIELD"});
    expect_errors("@bitfield(0, 3, 0) fn f(p: raw<i32>) -> u64 { return 0; }", {"E-BITFIELD"});
}

TEST(Bitfield, RejectsDuplicateAttributes) {
    expect_errors(
        "struct bits {}\n"
        "@bitfield(0, 3, 0)\n"
        "@bitfield(3, 5, 0)\n"
        "fn f(p: raw<bits>) -> u64;\n",
        {"E-BITFIELD"}
    );
}

}
