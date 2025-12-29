#include <gtest/gtest.h>

#include <string>
#include <tuple>

#include "interner.hpp"

namespace mosaic::base {

TEST(Interner, DeduplicatesEqualText) {
    Interner interner;

    const Symbol first = interner.intern("alpha");
    const Symbol second = interner.intern("beta");
    const Symbol again = interner.intern(std::string("alpha"));

    EXPECT_EQ(first, again);
    EXPECT_NE(first, second);
    EXPECT_EQ(interner.size(), 2U);
}

TEST(Interner, ResolvesStablyAcrossGrowth) {
    Interner interner;
    const Symbol first = interner.intern("first");
    const std::string_view view = interner.resolve(first);

    for (int i = 0; i < 5000; ++i) {
        std::ignore = interner.intern("name_" + std::to_string(i));
    }

    EXPECT_EQ(view, "first");
    EXPECT_EQ(interner.resolve(first), "first");
    EXPECT_EQ(interner.intern("first"), first);
}

}
