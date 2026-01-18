#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "diagnostics.hpp"
#include "format.hpp"
#include "source_map.hpp"
#include "stdlib.hpp"

namespace mosaic::stdlib {

namespace {

constexpr std::size_t max_lines = 750;

}

TEST(Embedded, EveryModuleIsEmbedded) {
    EXPECT_FALSE(modules().empty());
    EXPECT_NE(find("std.core.option"), nullptr);
    EXPECT_EQ(find("std.missing"), nullptr);
}

TEST(Embedded, ModulesAreSortedAndUnique) {
    const auto all = modules();
    const bool sorted = std::ranges::is_sorted(all, {}, &Module::path);
    EXPECT_TRUE(sorted);

    for (std::size_t i = 1; i < all.size(); ++i) {
        EXPECT_NE(all[i - 1].name, all[i].name);
    }
}

TEST(Embedded, EachModuleDeclaresItsOwnName) {
    for (const Module& module : modules()) {
        const std::string header = "module " + std::string(module.name) + ";\n";
        EXPECT_TRUE(module.text.starts_with(header)) << module.path;
    }
}

TEST(Embedded, EachModuleStaysUnderTheLineLimit) {
    for (const Module& module : modules()) {
        const auto lines = std::ranges::count(module.text, '\n');
        EXPECT_LE(static_cast<std::size_t>(lines), max_lines) << module.path;
    }
}

TEST(Embedded, EachModuleIsFormatted) {
    for (const Module& module : modules()) {
        base::SourceMap sources;
        base::Diagnostics diagnostics;
        const auto file = sources.add(std::string(module.path), std::string(module.text));
        ASSERT_TRUE(file.has_value()) << module.path;

        const auto formatted = fmt::format_source(*file, sources.file(*file).text(), diagnostics);
        ASSERT_TRUE(formatted.has_value()) << module.path;
        EXPECT_EQ(*formatted, module.text) << module.path;
    }
}

}
