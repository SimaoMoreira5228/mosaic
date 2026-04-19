#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "ast/arena.hpp"
#include "ast/ids.hpp"
#include "parse_fixture.hpp"
#include "parser/scratch.hpp"

namespace mosaic::front {

TEST(Ast, IdsDefaultToInvalid) {
    EXPECT_FALSE(ExprId{}.valid());
    EXPECT_TRUE(ExprId{0}.valid());
    EXPECT_NE(ExprId{1}, ExprId{2});
}

TEST(Ast, ArenaHandsOutSequentialIds) {
    Arena<ExprTag, int> arena;

    const ExprId first = arena.add(10);
    const ExprId second = arena.add(20);

    EXPECT_EQ(first.value, 0U);
    EXPECT_EQ(second.value, 1U);
    EXPECT_EQ(arena[first], 10);
    EXPECT_EQ(arena[second], 20);
    EXPECT_EQ(arena.size(), 2U);
}

TEST(Ast, ListPoolStoresContiguousRanges) {
    ListPool<int> pool;
    const std::vector<int> a{1, 2, 3};
    const std::vector<int> b{4, 5};

    const List<int> first = pool.add(a);
    const List<int> second = pool.add(b);
    const List<int> empty = pool.add({});

    EXPECT_EQ(first.count, 3U);
    EXPECT_EQ(pool[first][2], 3);
    EXPECT_EQ(pool[second].size(), 2U);
    EXPECT_EQ(pool[second][0], 4);
    EXPECT_TRUE(empty.empty());
    EXPECT_TRUE(pool[empty].empty());
}

TEST(Ast, ScratchSupportsNestedUseOfOneBuffer) {
    std::vector<int> buffer;
    ListPool<int> pool;

    Scratch<int> outer(buffer);
    outer.push(1);
    {
        Scratch<int> inner(buffer);
        inner.push(100);
        inner.push(200);
        const List<int> inner_list = inner.finish(pool);
        EXPECT_EQ(inner_list.count, 2U);
    }
    outer.push(2);

    const List<int> outer_list = outer.finish(pool);

    EXPECT_EQ(outer_list.count, 2U);
    EXPECT_EQ(pool[outer_list][0], 1);
    EXPECT_EQ(pool[outer_list][1], 2);
    EXPECT_TRUE(buffer.empty());
}

TEST(Ast, ScratchDiscardsUnfinishedEntries) {
    std::vector<int> buffer;

    {
        Scratch<int> scratch(buffer);
        scratch.push(1);
        scratch.push(2);
        EXPECT_EQ(scratch.size(), 2U);
    }

    EXPECT_TRUE(buffer.empty());
}

TEST(Ast, ParsingInternsRepeatedNamesOnce) {
    const Parsed parsed = parse_source("fn a() { x + x + x }");

    ASSERT_TRUE(parsed.ok());
    EXPECT_EQ(parsed.interner.size(), 3U);
}

TEST(Ast, NodeSizesStayCompact) {
    EXPECT_LE(sizeof(Expr), 44U);
    EXPECT_LE(sizeof(Stmt), 36U);
    EXPECT_LE(sizeof(Type), 32U);
    EXPECT_LE(sizeof(Pattern), 40U);
}

}
