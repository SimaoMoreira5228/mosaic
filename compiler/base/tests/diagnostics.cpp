#include <gtest/gtest.h>

#include "diagnostics.hpp"

namespace mosaic::base {

TEST(Diagnostics, CountsOnlyErrors) {
    Diagnostics diagnostics;

    diagnostics.warning("W-TEST", FileId{0}, Span{0, 1}, "careful");
    EXPECT_FALSE(diagnostics.has_errors());

    diagnostics.error("E-TEST", FileId{0}, Span{0, 1}, "broken");
    EXPECT_TRUE(diagnostics.has_errors());
    EXPECT_EQ(diagnostics.error_count(), 1U);
    EXPECT_EQ(diagnostics.all().size(), 2U);
}

TEST(Diagnostics, NotesAreNotErrors) {
    Diagnostics diagnostics;

    diagnostics.note("E-TEST", FileId{0}, Span{0, 1}, "first defined here");

    EXPECT_FALSE(diagnostics.has_errors());
    ASSERT_EQ(diagnostics.all().size(), 1U);
    EXPECT_EQ(diagnostics.all().front().severity, Severity::Note);
}

TEST(Diagnostics, RendersSourceExcerpt) {
    SourceMap sources;
    const auto file = sources.add("demo.mos", "let x = $;\n");
    ASSERT_TRUE(file.has_value());

    Diagnostics diagnostics;
    diagnostics.error("E-LEX-UNEXPECTED-CHARACTER", *file, Span{8, 9}, "unexpected character");

    const std::string expected = "error[E-LEX-UNEXPECTED-CHARACTER]: unexpected character\n"
                                 "  --> demo.mos:1:9\n"
                                 "  |\n"
                                 "1 | let x = $;\n"
                                 "  |         ^\n";
    EXPECT_EQ(render(diagnostics.all().front(), sources), expected);
}

}
