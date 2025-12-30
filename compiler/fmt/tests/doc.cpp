#include <gtest/gtest.h>

#include <string>

#include "doc/doc.hpp"
#include "doc/layout.hpp"

namespace mosaic::fmt {

namespace {

DocId word(DocArena& arena, std::string_view text) {
    return arena.literal(text);
}

DocId call(DocArena& arena, std::string_view name, std::initializer_list<std::string_view> args) {
    const std::size_t mark = arena.mark();
    std::size_t index = 0;
    for (const std::string_view arg : args) {
        if (index++ > 0) {
            arena.push(word(arena, ","));
            arena.push(arena.line());
        }
        arena.push(word(arena, arg));
    }
    const DocId body = arena.concat_from(mark);

    const DocId inner = arena.concat({
        word(arena, name),
        word(arena, "("),
        arena.indent(arena.concat({arena.soft_line(), body})),
        arena.if_break(word(arena, ","), arena.nil()),
        arena.soft_line(),
        word(arena, ")"),
    });
    return arena.group(inner);
}

}

TEST(Layout, EmptyDocumentIsEmpty) {
    DocArena arena("");
    EXPECT_EQ(layout(arena, arena.nil()), "");
}

TEST(Layout, GroupStaysFlatWhenItFits) {
    DocArena arena("");
    const DocId doc = call(arena, "f", {"a", "b", "c"});
    EXPECT_EQ(layout(arena, doc), "f(a, b, c)");
}

TEST(Layout, GroupBreaksWhenTooWide) {
    DocArena arena("");
    const std::string long_arg(60, 'x');
    const DocId doc = call(arena, "f", {long_arg, long_arg});
    EXPECT_EQ(layout(arena, doc), "f(\n    " + long_arg + ",\n    " + long_arg + ",\n)");
}

TEST(Layout, TrailingCommaOnlyWhenBroken) {
    DocArena arena("");
    const DocId flat = call(arena, "f", {"a"});
    EXPECT_EQ(layout(arena, flat), "f(a)");
}

TEST(Layout, HardLineForcesEnclosingGroupsToBreak) {
    DocArena arena("");
    const DocId inner = arena.concat({word(arena, "a"), arena.hard_line(), word(arena, "b")});
    const DocId doc = arena.group(arena.concat({word(arena, "{"), arena.line(), inner}));
    EXPECT_EQ(layout(arena, doc), "{\na\nb");
}

TEST(Layout, IndentAppliesAfterLineBreaks) {
    DocArena arena("");
    const DocId body = arena.concat({arena.hard_line(), word(arena, "x")});
    const DocId doc =
        arena.concat({word(arena, "{"), arena.indent(body), arena.hard_line(), word(arena, "}")});
    EXPECT_EQ(layout(arena, doc), "{\n    x\n}");
}

TEST(Layout, NestedIndentAccumulates) {
    DocArena arena("");
    const DocId inner = arena.indent(arena.concat({arena.hard_line(), word(arena, "deep")}));
    const DocId doc = arena.indent(arena.concat({arena.hard_line(), word(arena, "mid"), inner}));
    EXPECT_EQ(layout(arena, doc), "\n    mid\n        deep");
}

TEST(Layout, TrailingSpacesAreTrimmed) {
    DocArena arena("");
    const DocId doc = arena.concat({word(arena, "a "), arena.hard_line(), word(arena, "b")});
    EXPECT_EQ(layout(arena, doc), "a\nb");
}

TEST(Layout, LineSuffixFlushesAtNextNewline) {
    DocArena arena("");
    const DocId suffix = arena.line_suffix(word(arena, " // note"));
    const DocId doc = arena.concat(
        {word(arena, "a"), suffix, word(arena, "b"), arena.hard_line(), word(arena, "c")}
    );
    EXPECT_EQ(layout(arena, doc), "ab // note\nc");
}

TEST(Layout, LineSuffixIsFlushedAtTheEnd) {
    DocArena arena("");
    const DocId suffix = arena.line_suffix(word(arena, " // end"));
    EXPECT_EQ(layout(arena, arena.concat({word(arena, "a"), suffix})), "a // end");
}

TEST(Layout, LineStartDoesNotDuplicateNewlines) {
    DocArena arena("");
    const DocId doc =
        arena.concat({word(arena, "a"), arena.hard_line(), arena.line_start(), word(arena, "b")});
    EXPECT_EQ(layout(arena, doc), "a\nb");
}

TEST(Layout, LineStartBreaksMidLine) {
    DocArena arena("");
    const DocId doc = arena.concat({word(arena, "a"), arena.line_start(), word(arena, "b")});
    EXPECT_EQ(layout(arena, doc), "a\nb");
}

TEST(Layout, IfBreakPicksByEnclosingGroupMode) {
    DocArena arena("");
    const DocId choice = arena.if_break(word(arena, "B"), word(arena, "F"));
    EXPECT_EQ(layout(arena, arena.group(choice)), "F");

    const DocId forced = arena.group(arena.concat({choice, arena.break_parent()}));
    EXPECT_EQ(layout(arena, forced), "B");
}

TEST(Layout, RestOfLineCountsTowardsFit) {
    DocArena arena("");
    const std::string filler(94, 'x');
    const DocId group = call(arena, "f", {"a", "b"});
    const DocId doc = arena.concat({word(arena, filler), group, word(arena, ";")});
    const std::string text = layout(arena, doc);
    EXPECT_NE(text.find('\n'), std::string::npos);
}

TEST(Layout, SourceSlicesAreCopiedVerbatim) {
    DocArena arena("hello world");
    const DocId doc = arena.concat({arena.source(0, 5), arena.literal(" "), arena.source(6, 5)});
    EXPECT_EQ(layout(arena, doc), "hello world");
}

TEST(Layout, ConcatDropsNilAndCollapsesSingletons) {
    DocArena arena("");
    const DocId only = word(arena, "x");
    EXPECT_EQ(arena.concat({arena.nil(), only, arena.nil()}), only);
    EXPECT_EQ(arena.concat({arena.nil(), arena.nil()}), arena.nil());
}

TEST(Layout, WidthIsCountedInCodePoints) {
    EXPECT_EQ(display_width("abc"), 3U);
    EXPECT_EQ(display_width("\xc3\xa9\xc3\xa9"), 2U);
}

TEST(Layout, DeepNestingDoesNotOverflowTheStack) {
    DocArena arena("");
    DocId doc = word(arena, "x");
    for (int i = 0; i < 200000; ++i) {
        doc = arena.group(arena.concat({doc, arena.soft_line(), word(arena, "y")}));
    }

    const std::string text = layout(arena, doc);
    EXPECT_GT(text.size(), 200000U);
}

}
