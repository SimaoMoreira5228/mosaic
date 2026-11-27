#include <gtest/gtest.h>

#include "fuzz/oracle/ledger.hpp"

namespace {

using mosaic::fuzz::check_drop_ledger;

TEST(Ledger, BalancedOutputIsClean) {
    const auto verdict = check_drop_ledger("1\n2\n-2\n-1\n");

    EXPECT_FALSE(verdict.leaked);
    EXPECT_FALSE(verdict.double_dropped);
}

TEST(Ledger, MissingReleaseIsALeak) {
    const auto verdict = check_drop_ledger("1\n2\n-2\n");

    EXPECT_TRUE(verdict.leaked);
}

TEST(Ledger, RepeatedReleaseIsADoubleDrop) {
    const auto verdict = check_drop_ledger("1\n-1\n-1\n");

    EXPECT_TRUE(verdict.double_dropped);
}

TEST(Ledger, MarkersOutsideTheIdRangeAreIgnored) {
    const auto verdict = check_drop_ledger("5000\n7001\n3\n-3\n");

    EXPECT_FALSE(verdict.leaked);
    EXPECT_FALSE(verdict.double_dropped);
}

}
