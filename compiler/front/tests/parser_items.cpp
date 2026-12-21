#include <gtest/gtest.h>

#include "parse_fixture.hpp"

namespace mosaic::front {

TEST(ParserItems, ModuleDeclarationAndImports) {
    EXPECT_EQ(
        item_dump("module geometry;\nimport std.math;\n"),
        "(module geometry)\n(import std.math)\n"
    );
    EXPECT_EQ(item_dump("module a.b.c;"), "(module a.b.c)\n");
}

TEST(ParserItems, ModuleDeclarationIsOptional) {
    const Parsed parsed = parse_source("fn main() {}");

    EXPECT_TRUE(parsed.ok());
    EXPECT_FALSE(parsed.ast.module.has_declaration);
}

TEST(ParserItems, ModuleAttributeAfterDeclaration) {
    const Parsed parsed = parse_source("module legacy;\n@permissive;\nfn f() {}");

    ASSERT_TRUE(parsed.ok());
    ASSERT_TRUE(parsed.ast.module.has_declaration);

    const auto attrs = parsed.ast.attrs[parsed.ast.module.post_attrs];
    ASSERT_EQ(attrs.size(), 1U);
    EXPECT_EQ(parsed.interner.resolve(attrs[0].name), "permissive");
    EXPECT_TRUE(attrs[0].args.empty());
}

TEST(ParserItems, ItemAttributeRightAfterModuleDeclaration) {
    EXPECT_EQ(
        item_dump("module shapes;\n@inline fn f() {}"),
        "(module shapes)\n(fn @inline f () (block))\n"
    );
}

TEST(ParserItems, ImportAliases) {
    EXPECT_EQ(item_dump("import std.math as m;"), "(import std.math as m)\n");
    EXPECT_EQ(item_dump("import foo as bar;"), "(import foo as bar)\n");
}

TEST(ParserItems, CImports) {
    EXPECT_EQ(
        item_dump("import c \"vendor/sqlite/sqlite3.h\" as sqlite;"),
        "(import c \"vendor/sqlite/sqlite3.h\" as sqlite)\n"
    );
    EXPECT_EQ(
        item_dump("import c \"x.h\" as sq strip_prefix(\"sqlite3_\");"),
        "(import c \"x.h\" as sq strip \"sqlite3_\")\n"
    );
    EXPECT_EQ(
        item_dump("import c \"x.h\" with \"x.c\" as sq;"),
        "(import c \"x.h\" with \"x.c\" as sq)\n"
    );
    EXPECT_EQ(
        item_dump("import c \"x.h\" with \"x.c\" as sq strip_prefix(\"x_\");"),
        "(import c \"x.h\" with \"x.c\" as sq strip \"x_\")\n"
    );
    EXPECT_EQ(
        item_dump("extern \"C\" fn puts(value: raw<c_char>) -> c_int;"),
        "(fn extern \"C\" puts (value:(raw c_char)) -> c_int)\n"
    );
}

TEST(ParserItems, ModuleNamedCIsStillAPath) {
    EXPECT_EQ(item_dump("import c;"), "(import c)\n");
}

TEST(ParserItems, FunctionWithGenericsAndBounds) {
    EXPECT_EQ(
        item_dump("fn clamp<T: Ordered>(value: T, low: T, high: T) -> T { return low; }"),
        "(fn clamp<T:Ordered> (value:T low:T high:T) -> T (block (return low)))\n"
    );
    EXPECT_EQ(item_dump("fn f<A: B + C, D>() {}"), "(fn f<A:B+C,D> () (block))\n");
}

TEST(ParserItems, FunctionWithoutReturnTypeOrBody) {
    EXPECT_EQ(
        item_dump("fn read(path: string_view) -> Result<string, ReadError>;"),
        "(fn read (path:string_view) -> Result<string,ReadError>)\n"
    );
    EXPECT_EQ(item_dump("fn nothing() {}"), "(fn nothing () (block))\n");
}

TEST(ParserItems, FunctionModifiers) {
    EXPECT_EQ(item_dump("pub fn f() {}"), "(fn pub f () (block))\n");
    EXPECT_EQ(
        item_dump("const fn g() -> i32 { return 1; }"),
        "(fn const g () -> i32 (block (return 1)))\n"
    );
    EXPECT_EQ(item_dump("unsafe fn h();"), "(fn unsafe h ())\n");
    EXPECT_EQ(item_dump("pub static unsafe const fn k();"), "(fn pub static unsafe const k ())\n");
}

TEST(ParserItems, Attributes) {
    EXPECT_EQ(item_dump("@inline fn f() {}"), "(fn @inline f () (block))\n");
    EXPECT_EQ(item_dump("@export(\"c_name\") pub fn f();"), "(fn @export(\"c_name\") pub f ())\n");
    EXPECT_EQ(
        item_dump("@repr(C) @deprecated(\"old\") struct P : Copy, Eq { x: i32; }"),
        "(struct @repr(C) @deprecated(\"old\") P : Copy Eq\n  (field x:i32))\n"
    );
}

TEST(ParserItems, ReceiverKinds) {
    const Parsed parsed = parse_source(
        "struct C { fn a(self) {} fn b(&self) {} fn c(&mut self, x: i32) {} static fn d() {} }"
    );

    ASSERT_TRUE(parsed.ok());
    const ItemId id = parsed.ast.item_lists[parsed.ast.module.items][0];
    const auto& item = std::get<StructItem>(parsed.ast.items[id].data);
    const auto methods = parsed.ast.item_lists[item.methods];

    ASSERT_EQ(methods.size(), 4U);
    EXPECT_EQ(std::get<FnItem>(parsed.ast.items[methods[0]].data).receiver, Receiver::Value);
    EXPECT_EQ(std::get<FnItem>(parsed.ast.items[methods[1]].data).receiver, Receiver::Ref);
    EXPECT_EQ(std::get<FnItem>(parsed.ast.items[methods[2]].data).receiver, Receiver::RefMut);
    EXPECT_EQ(std::get<FnItem>(parsed.ast.items[methods[3]].data).receiver, Receiver::None);
    EXPECT_TRUE(std::get<FnItem>(parsed.ast.items[methods[3]].data).is_static);
}

TEST(ParserItems, StructWithFieldsMethodsAndConformance) {
    EXPECT_EQ(
        item_dump(
            "struct Circle : Drawable, Other<i32> {"
            " radius: f32; pub z: i32;"
            " fn draw(&self, canvas: &mut Canvas) { canvas.circle(radius); } }"
        ),
        "(struct Circle : Drawable Other<i32>\n"
        "  (field radius:f32)\n"
        "  (field pub z:i32)\n"
        "  (fn draw (&self canvas:(&mut Canvas)) (block (mcall canvas circle radius))))\n"
    );
}

TEST(ParserItems, GenericStructWithArrayAndRawFields) {
    EXPECT_EQ(
        item_dump("struct G<T> { v: raw<T>; data: u8[4]; }"),
        "(struct G<T>\n  (field v:(raw T))\n  (field data:(array u8 4)))\n"
    );
}

TEST(ParserItems, ConfinedAttributeIsKeptOnTypeDeclarations) {
    EXPECT_EQ(
        item_dump("@confined struct Handle<T> { index: usize; }"),
        "(struct @confined Handle<T>\n  (field index:usize))\n"
    );
    EXPECT_EQ(
        item_dump("@confined enum State { Open, Closed }"),
        "(enum @confined State Open Closed)\n"
    );
}

TEST(ParserItems, EmptyStruct) {
    EXPECT_EQ(item_dump("pub struct Unit {}"), "(struct pub Unit)\n");
}

TEST(ParserItems, EnumVariantsUnitTupleAndStruct) {
    EXPECT_EQ(
        item_dump("enum Shape { Circle(f32), Rect { w: f32, h: f32 }, Unit, }"),
        "(enum Shape (Circle f32) (Rect w:f32 h:f32) Unit)\n"
    );
    EXPECT_EQ(
        item_dump("enum ReadError { NotFound, AccessDenied, InvalidEncoding }"),
        "(enum ReadError NotFound AccessDenied InvalidEncoding)\n"
    );
    EXPECT_EQ(
        item_dump("pub enum DbError { OpenFailed(i32), Busy, Other(i32) }"),
        "(enum pub DbError (OpenFailed i32) Busy (Other i32))\n"
    );
}

TEST(ParserItems, GenericEnum) {
    EXPECT_EQ(item_dump("enum Option<T> { Some(T), None }"), "(enum Option<T> (Some T) None)\n");
}

TEST(ParserItems, Interfaces) {
    EXPECT_EQ(
        item_dump(
            "interface Drawable { fn draw(&self, canvas: &mut Canvas); fn id(self) -> i32; }"
        ),
        "(interface Drawable\n"
        "  (fn draw (&self canvas:(&mut Canvas)))\n"
        "  (fn id (self) -> i32))\n"
    );
}

TEST(ParserItems, Extensions) {
    EXPECT_EQ(
        item_dump("extend Vec2 { fn normalized(&self) -> Vec2 { return self; } }"),
        "(extend Vec2\n  (fn normalized (&self) -> Vec2 (block (return self))))\n"
    );
}

TEST(ParserItems, GenericExtensions) {
    EXPECT_EQ(
        item_dump("extend<T, E: Copy> Result<T, E> { fn ok(&self) -> bool { return true; } }"),
        "(extend<T,E:Copy> Result<T,E>\n  (fn ok (&self) -> bool (block (return true))))\n"
    );
}

TEST(ParserItems, ExtensionWithConformance) {
    EXPECT_EQ(
        item_dump(
            "extend AppError : From<IoError> {"
            " static fn from(e: IoError) -> AppError { return AppError.Io(e); } }"
        ),
        "(extend AppError : From<IoError>\n"
        "  (fn static from (e:IoError) -> AppError (block (return (mcall AppError Io e)))))\n"
    );
}

TEST(ParserItems, ConstItems) {
    EXPECT_EQ(item_dump("const LIMIT: usize = 256;"), "(const LIMIT usize 256)\n");
    EXPECT_EQ(
        item_dump("pub const NAME: string_view = \"x\";"),
        "(const pub NAME string_view \"x\")\n"
    );
}

TEST(ParserItems, DistinctAndAliasTypes) {
    EXPECT_EQ(item_dump("distinct type Meters = f64;"), "(distinct Meters f64)\n");
    EXPECT_EQ(item_dump("type Id = u32;"), "(type Id u32)\n");
}

TEST(ParserItems, TestBlocks) {
    EXPECT_EQ(item_dump("test \"adds\" { let x = 1; }"), "(test \"adds\" (block (let x - 1)))\n");
}

TEST(ParserItems, ItemSpansCoverTheWholeItem) {
    const Parsed parsed = parse_source("  pub fn f() {}  ");

    ASSERT_TRUE(parsed.ok());
    const ItemId id = parsed.ast.item_lists[parsed.ast.module.items][0];
    EXPECT_EQ(parsed.ast.items[id].span.start, 2U);
    EXPECT_EQ(parsed.ast.items[id].span.end, 15U);
    EXPECT_TRUE(parsed.ast.items[id].is_pub);
}

TEST(ParserItems, EmptyFileHasNoItems) {
    const Parsed parsed = parse_source("");

    EXPECT_TRUE(parsed.ok());
    EXPECT_TRUE(parsed.ast.module.items.empty());
    EXPECT_TRUE(parsed.ast.module.imports.empty());
}

}
