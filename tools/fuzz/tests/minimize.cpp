#include <gtest/gtest.h>

#include <algorithm>

#include "fuzz/minimize/minimize.hpp"

namespace {

using mosaic::fuzz::minimize_lines;
using mosaic::fuzz::MinimizeBudget;

TEST(Minimize, KeepsOnlyTheLinesTheFailureNeeds) {
    const std::vector<std::string> lines = {
        "prelude",
        "    a;",
        "    b;",
        "    culprit;",
        "    c;",
        "    if x {",
        "        d;",
        "    }",
    };

    const auto still_fails = [](const std::vector<std::string>& candidate) {
        return std::ranges::find(candidate, "    culprit;") != candidate.end();
    };

    const auto reduced = minimize_lines(lines, 1, still_fails, MinimizeBudget{});

    EXPECT_EQ(reduced, (std::vector<std::string>{"prelude", "    culprit;"}));
}

TEST(Minimize, NeverTouchesTheProtectedPrefix) {
    const std::vector<std::string> lines = {"keep", "    a;"};
    const auto still_fails = [](const std::vector<std::string>&) {
        return true;
    };

    const auto reduced = minimize_lines(lines, 1, still_fails, MinimizeBudget{});

    EXPECT_EQ(reduced, (std::vector<std::string>{"keep"}));
}

}
