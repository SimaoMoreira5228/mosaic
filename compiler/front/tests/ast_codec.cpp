#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "ast/codec.hpp"
#include "parse_fixture.hpp"

namespace mosaic::front {

namespace {

constexpr std::string_view sample = R"(
@reloadable
module sample;
import util;
import c "stdio.h" as c;

pub struct Point<T> : Copy {
    pub x: T;
    y: i32;
    pub fn get(&self) -> T { return self.x; }
}

pub enum Shape {
    Empty,
    Circle { r: f64 },
    Rect(f64, f64),
}

interface Show {
    fn show(&self) -> i32;
}

extend Point<i32> {
    fn sum(&self, factor: i32) -> i32 {
        if self.x > 0 { return self.x * factor; } else { return 0; }
    }
}

pub const LIMIT: i32 = 4;
distinct type Meters = f64;

pub fn work(values: slice<i32>, flag: bool) -> i32 {
    var total = 0;
    for value in values {
        total = match value {
            0 => total + 1,
            other => total + other,
        };
    }
    let f = each(1) { x => x + 1 };
    let zeros = [0u8; 16];
    let p = Point { x: 1, y: 2 };
    if flag { return f + p.get(); }
    return total + LIMIT;
}

test "works" {
    assert(work([1, 2, 3], true) > 0);
}
)";

}

TEST(AstCodec, RoundTripsComplexModule) {
    Parsed original = parse_source(std::string(sample));
    ASSERT_TRUE(original.ok()) << original.codes().front();
    const std::string before = original.dump_all();
    const std::string encoded = encode_ast(original.ast, original.interner);

    base::Interner restored_interner;
    Ast restored;
    ASSERT_TRUE(decode_ast(encoded, restored_interner, restored));
    EXPECT_EQ(dump(restored, restored_interner), before);
    EXPECT_EQ(restored.exprs.size(), original.ast.exprs.size());
    EXPECT_EQ(restored.items.size(), original.ast.items.size());
    EXPECT_EQ(restored.types.size(), original.ast.types.size());
    EXPECT_EQ(restored.patterns.size(), original.ast.patterns.size());
    EXPECT_EQ(restored.stmts.size(), original.ast.stmts.size());
    EXPECT_EQ(restored.strings.data(), original.ast.strings.data());

    const std::string again = encode_ast(restored, restored_interner);
    EXPECT_EQ(again, encoded);
}

TEST(AstCodec, RejectsTruncatedAndCorruptBytes) {
    Parsed original = parse_source(std::string(sample));
    ASSERT_TRUE(original.ok()) << original.codes().front();
    const std::string encoded = encode_ast(original.ast, original.interner);

    base::Interner interner;
    Ast ast;
    EXPECT_FALSE(
        decode_ast(std::string_view(encoded).substr(0, encoded.size() / 2), interner, ast)
    );
    EXPECT_FALSE(decode_ast("not an ast", interner, ast));

    EXPECT_FALSE(
        decode_ast(std::string_view(encoded).substr(0, encoded.size() - 1), interner, ast)
    );
    std::string extra = encoded;
    extra.push_back('x');
    EXPECT_FALSE(decode_ast(extra, interner, ast));
    std::string magic = encoded;
    magic[0] = 'X';
    EXPECT_FALSE(decode_ast(magic, interner, ast));
}

}
