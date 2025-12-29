#include <gtest/gtest.h>

#include "source_map.hpp"

namespace mosaic::base {

TEST(SourceFile, ResolvesLineAndColumn) {
    SourceFile file("a.mos", "let x;\nvar y;\n\nz");

    EXPECT_EQ(file.line_count(), 4U);

    const auto first = file.line_column(0);
    EXPECT_EQ(first.line, 1U);
    EXPECT_EQ(first.byte_column, 1U);

    const auto second = file.line_column(11);
    EXPECT_EQ(second.line, 2U);
    EXPECT_EQ(second.byte_column, 5U);

    const auto last = file.line_column(15);
    EXPECT_EQ(last.line, 4U);
    EXPECT_EQ(last.byte_column, 1U);
}

TEST(SourceFile, ReturnsLineTextWithoutTerminator) {
    SourceFile file("a.mos", "one\r\ntwo\nthree");

    EXPECT_EQ(file.line_text(1), "one");
    EXPECT_EQ(file.line_text(2), "two");
    EXPECT_EQ(file.line_text(3), "three");
    EXPECT_EQ(file.line_text(4), "");
}

TEST(SourceFile, SliceRejectsOutOfRangeSpans) {
    SourceFile file("a.mos", "hello");

    EXPECT_EQ(file.slice(Span{1, 3}), "el");
    EXPECT_EQ(file.slice(Span{3, 9}), "");
    EXPECT_EQ(file.slice(Span{4, 2}), "");
}

TEST(SourceMap, AssignsSequentialIds) {
    SourceMap map;

    const auto first = map.add("a.mos", "x");
    const auto second = map.add("b.mos", "y");

    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(first->value, 0U);
    EXPECT_EQ(second->value, 1U);
    EXPECT_EQ(map.file(*second).path(), "b.mos");
    EXPECT_EQ(map.size(), 2U);
}

TEST(SourceMap, RejectsInvalidUtf8) {
    SourceMap map;

    const auto added = map.add("bad.mos", "let x = \xFF;");

    ASSERT_FALSE(added.has_value());
    EXPECT_EQ(added.error(), SourceMapError::InvalidUtf8);
    EXPECT_EQ(map.size(), 0U);
}

}
