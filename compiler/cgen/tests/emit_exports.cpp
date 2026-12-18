#include <gtest/gtest.h>

#include "emitted.hpp"

namespace mosaic::cgen {

namespace {

TEST(Emit, ExportsCallTheInternalFunction) {
    const Emitted emitted(
        "@export(\"c_add\") pub fn add(a: i32, b: i32) -> i32 { return a + b; }\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {}
        }
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("int32_t c_add(int32_t a1, int32_t a2)"), std::string::npos);
    EXPECT_NE(emitted.out.find("_M1_4_main3_add_"), std::string::npos);
    EXPECT_NE(emitted.out.find("(mo_a1, mo_a2);"), std::string::npos);
}

TEST(Emit, ExportWrappersCarryFunctionAttributes) {
    const Emitted emitted(
        "@noinline @export(\"c_cold\") pub fn cold() -> i32 { return 1; }\n"
        "@used @export(\"c_kept\") pub fn kept() -> i32 { return 2; }\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {}
        }
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("MO_NOINLINE int32_t c_cold(void)"), std::string::npos);
    EXPECT_NE(emitted.out.find("MO_USED int32_t c_kept(void)"), std::string::npos);
}

TEST(Emit, ExportsLowerSlicesAndStrings) {
    const Emitted emitted(
        "@export(\"c_len\") pub fn len(s: string_view) -> usize { return s.len(); }\n"
        "@export(\"c_total\") pub fn total(s: slice<i32>) -> i64 { return 0; }\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {}
        }
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("typedef struct mosaic_string_view"), std::string::npos);
    EXPECT_NE(emitted.out.find("typedef struct mosaic_slice_int32_t"), std::string::npos);
    EXPECT_NE(emitted.out.find("uint64_t c_len(mosaic_string_view a1)"), std::string::npos);
    EXPECT_NE(emitted.out.find("int64_t c_total(mosaic_slice_int32_t a1)"), std::string::npos);
    EXPECT_NE(emitted.out.find("_Static_assert(sizeof(mosaic_string_view)"), std::string::npos);
}

TEST(Emit, ExportsByteViews) {
    const Emitted emitted(
        "@export(\"c_bytes\") pub fn bytes(data: byte_view) -> byte_view { return data; }\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {}
        }
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("typedef struct mosaic_byte_view"), std::string::npos);
    EXPECT_NE(emitted.out.find("mosaic_byte_view c_bytes(mosaic_byte_view a1)"), std::string::npos);
    EXPECT_NE(
        emitted.out.find(
            "_Static_assert(offsetof(mosaic_byte_view, len) == offsetof(mo_bytes, len)"
        ),
        std::string::npos
    );
    EXPECT_NE(
        emitted.out.find("return (mosaic_byte_view){ (const uint8_t*)mo_ret.ptr"),
        std::string::npos
    );
}

TEST(Emit, ExportsOptionReferencesAsNullPointers) {
    const Emitted emitted(
        "@export(\"c_pick\") pub fn pick(v: Option<&i32>) -> Option<&i32> { return v; }\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {}
        }
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("int32_t* c_pick(int32_t* a1)"), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_a1.tag = 1;"), std::string::npos);
    EXPECT_NE(
        emitted.out.find("mo_ret.tag == 0 ? (int32_t*)mo_ret.u.v0.f0 : NULL"),
        std::string::npos
    );
}

TEST(Emit, ExportsPayloadFreeEnumsAndVoidPointers) {
    const Emitted emitted(
        "pub enum Mode { Off, On }\n"
        "@export(\"c_next\") pub fn next(mode: Mode) -> Mode { return mode; }\n"
        "@export(\"c_ptr\") pub fn ptr(p: raw<void>) -> raw<void> { return p; }\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {}
        }
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("int32_t c_next(int32_t a1)"), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_a1.tag = (int32_t)a1;"), std::string::npos);
    EXPECT_NE(emitted.out.find("return (int32_t)mo_ret.tag;"), std::string::npos);
    EXPECT_NE(emitted.out.find("void* c_ptr(void* a1)"), std::string::npos);
    EXPECT_NE(emitted.out.find("_Static_assert(sizeof(mo_t"), std::string::npos);
}

TEST(Emit, ExportsEnumsWithDeclaredTagReprs) {
    const Emitted emitted(
        "@repr(u8) pub enum Tiny { Zero, One, Two }\n"
        "@export(\"c_next\") pub fn next(value: Tiny) -> Tiny {\n"
        "    return match value {\n"
        "        Tiny.Zero => Tiny.One,\n"
        "        Tiny.One => Tiny.Two,\n"
        "        Tiny.Two => Tiny.Zero,\n"
        "    };\n"
        "}\n"
        "@repr(i16) pub enum Signed { Empty, Value(i32) }\n"
        "@export(\"c_signed\") pub fn signed_next(value: Signed) -> Signed {\n"
        "    return match value {\n"
        "        Signed.Empty => Signed.Empty,\n"
        "        Signed.Value(inner) => Signed.Value(inner + 1),\n"
        "    };\n"
        "}\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {}
        }
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("struct mo_t0_Tiny {\n    uint8_t tag;"), std::string::npos);
    EXPECT_NE(emitted.out.find("struct mo_t1_Signed {\n    int16_t tag;"), std::string::npos);
    EXPECT_NE(emitted.out.find("uint8_t c_next(uint8_t a1)"), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_a1.tag = (uint8_t)a1;"), std::string::npos);
    EXPECT_NE(emitted.out.find("return (uint8_t)mo_ret.tag;"), std::string::npos);
    EXPECT_NE(
        emitted.out.find("mosaic_enum_Signed c_signed(mosaic_enum_Signed a1)"),
        std::string::npos
    );
    EXPECT_NE(emitted.out.find("mo_a1.tag = (int16_t)a1.tag;"), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_out.tag = (int16_t)mo_ret.tag;"), std::string::npos);
    EXPECT_NE(
        emitted.out.find("_Static_assert(sizeof(mo_t0_Tiny) == sizeof(uint8_t),"),
        std::string::npos
    );

    const mir::Env env{
        .package = emitted.resolved.package,
        .typed = emitted.typed,
        .interner = emitted.interner,
    };
    std::string header;
    const auto result = emit_header(emitted.mir, env, header);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(header.find("uint8_t c_next(uint8_t);"), std::string::npos);
    EXPECT_NE(
        header.find("typedef struct mosaic_enum_Signed {\n    int16_t tag;"),
        std::string::npos
    );
    EXPECT_NE(
        header.find("sizeof(((mosaic_enum_Signed*)0)->tag) == sizeof(int16_t)"),
        std::string::npos
    );
    EXPECT_NE(
        header.find("offsetof(mosaic_enum_Signed, u.v1) >= sizeof(int16_t)"),
        std::string::npos
    );
}

TEST(Emit, ExportsEnumsWithPayloads) {
    const Emitted emitted(
        "@repr(C) pub struct Point { x: i32; y: i32; }\n"
        "pub enum Shape { Dot, Circle(i32), Rect(i32, i32) }\n"
        "pub enum Event { Empty, Point(Point), Link(&Point) }\n"
        "@export(\"c_area\") pub fn area(s: Shape) -> i32 {\n"
        "    return match s {\n"
        "        Shape.Dot => 0,\n"
        "        Shape.Circle(r) => 3 * r * r,\n"
        "        Shape.Rect(w, h) => w * h,\n"
        "    };\n"
        "}\n"
        "@export(\"c_grow\") pub fn grow(s: Shape, by: i32) -> Shape {\n"
        "    return match s {\n"
        "        Shape.Dot => Shape.Dot,\n"
        "        Shape.Circle(r) => Shape.Circle(r + by),\n"
        "        Shape.Rect(w, h) => Shape.Rect(w + by, h + by),\n"
        "    };\n"
        "}\n"
        "@export(\"c_event\") pub fn event(e: Event) -> i32 {\n"
        "    return match e {\n"
        "        Event.Empty => 0,\n"
        "        Event.Point(p) => p.x + p.y,\n"
        "        Event.Link(p) => p.x - p.y,\n"
        "    };\n"
        "}\n"
        "@export(\"c_event_make\") pub fn event_make(value: i32) -> Event {\n"
        "    if value == 0 {\n"
        "        return Event.Empty;\n"
        "    }\n"
        "    return Event.Point(Point { x: value, y: value + 1 });\n"
        "}\n"
        "@export(\"c_event_ptr\") pub fn event_ptr(e: raw<Event>) -> raw<Event> {\n"
        "    return e;\n"
        "}\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {}
        }
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_TRUE(emitted.stable);
    EXPECT_NE(emitted.out.find("typedef struct mosaic_enum_Shape {"), std::string::npos);
    EXPECT_NE(emitted.out.find("typedef struct mosaic_enum_Event {"), std::string::npos);
    EXPECT_NE(emitted.out.find("    int32_t tag;"), std::string::npos);
    EXPECT_NE(emitted.out.find("        } v1;"), std::string::npos);
    EXPECT_NE(emitted.out.find("        } v2;"), std::string::npos);
    EXPECT_NE(emitted.out.find("mosaic_Point f0;"), std::string::npos);
    EXPECT_NE(emitted.out.find("mosaic_Point* f0;"), std::string::npos);
    EXPECT_NE(
        emitted.out.find("mosaic_enum_Shape c_grow(mosaic_enum_Shape a1, int32_t a2)"),
        std::string::npos
    );
    EXPECT_NE(emitted.out.find("mo_a1.u.v1.f0 = a1.u.v1.f0;"), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_a1.u.v2.f0 = a1.u.v2.f0;"), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_a1.u.v2.f1 = a1.u.v2.f1;"), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_out.u.v1.f0 = mo_ret.u.v1.f0;"), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_out.u.v2.f1 = mo_ret.u.v2.f1;"), std::string::npos);
    EXPECT_NE(emitted.out.find("memcpy(&mo_a1.u.v1.f0, &a1.u.v1.f0"), std::string::npos);
    EXPECT_NE(emitted.out.find("memcpy(&mo_out.u.v1.f0, &mo_ret.u.v1.f0"), std::string::npos);
    EXPECT_NE(
        emitted.out.find("mosaic_enum_Event* c_event_ptr(mosaic_enum_Event* a1)"),
        std::string::npos
    );
    EXPECT_NE(
        emitted.out.find("offsetof(mosaic_enum_Shape, u.v1) == offsetof(mo_t"),
        std::string::npos
    );
    EXPECT_NE(
        emitted.out.find("offsetof(mosaic_enum_Shape, tag) == offsetof(mo_t"),
        std::string::npos
    );
    EXPECT_NE(
        emitted.out.find("sizeof(((mosaic_enum_Shape*)0)->u.v1) == sizeof(((mo_t"),
        std::string::npos
    );

    const mir::Env env{
        .package = emitted.resolved.package,
        .typed = emitted.typed,
        .interner = emitted.interner,
    };
    std::string header;
    const auto result = emit_header(emitted.mir, env, header);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(header.find("typedef struct mosaic_enum_Shape {"), std::string::npos);
    EXPECT_NE(header.find("} v2;"), std::string::npos);
    EXPECT_NE(
        header.find("mosaic_enum_Shape c_grow(mosaic_enum_Shape, int32_t);"),
        std::string::npos
    );
    EXPECT_NE(
        header.find("mosaic_enum_Event* c_event_ptr(mosaic_enum_Event*);"),
        std::string::npos
    );
    EXPECT_NE(header.find("mosaic_enum_Event c_event_make(int32_t);"), std::string::npos);
    EXPECT_NE(
        header.find("static_assert(offsetof(mosaic_enum_Shape, u.v1) >= sizeof(int32_t),"),
        std::string::npos
    );
}

TEST(Emit, ExportsReprCStructs) {
    const Emitted emitted(
        "@repr(C) pub struct Point { x: i32; y: i32; }\n"
        "@repr(C) pub struct Pair { first: Point; values: i32[2]; cells: i32[2][3]; }\n"
        "@export(\"c_add\") pub fn add(a: Point, b: Point) -> Point {\n"
        "    return Point { x: a.x + b.x, y: a.y + b.y };\n"
        "}\n"
        "@export(\"c_sum\") pub fn sum(p: Pair) -> i32 {\n"
        "    return p.first.x + p.values[0];\n"
        "}\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {}
        }
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("typedef struct mosaic_Point mosaic_Point;"), std::string::npos);
    EXPECT_NE(emitted.out.find("int32_t x;"), std::string::npos);
    EXPECT_NE(emitted.out.find("mosaic_Point first;"), std::string::npos);
    EXPECT_NE(emitted.out.find("int32_t values[2];"), std::string::npos);
    EXPECT_NE(emitted.out.find("int32_t cells[3][2];"), std::string::npos);
    EXPECT_NE(
        emitted.out.find("mosaic_Point c_add(mosaic_Point a1, mosaic_Point a2)"),
        std::string::npos
    );
    EXPECT_NE(emitted.out.find("memcpy(&mo_out, &mo_ret, sizeof(mo_out));"), std::string::npos);
    EXPECT_NE(emitted.out.find("offsetof(mosaic_Point, x) == offsetof(mo_t"), std::string::npos);

    const mir::Env env{
        .package = emitted.resolved.package,
        .typed = emitted.typed,
        .interner = emitted.interner,
    };
    std::string header;
    const auto result = emit_header(emitted.mir, env, header);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(
        header.find("struct mosaic_Point {\n    int32_t x;\n    int32_t y;\n};"),
        std::string::npos
    );
    EXPECT_NE(header.find("mosaic_Point c_add(mosaic_Point, mosaic_Point);"), std::string::npos);
}

TEST(Emit, ExportsOptionAndResultValues) {
    const Emitted emitted(
        "@repr(C) pub struct Point { x: i32; y: i32; }\n"
        "@export(\"c_option\") pub fn option_inc(v: Option<i32>) -> Option<i32> {\n"
        "    return v;\n"
        "}\n"
        "@export(\"c_result\") pub fn result_map(v: Result<i32, i32>) -> Result<i32, i32> {\n"
        "    return v;\n"
        "}\n"
        "@export(\"c_point\") pub fn point(v: Option<Point>) -> Option<Point> {\n"
        "    return v;\n"
        "}\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {}
        }
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("typedef struct mosaic_option_int32_t"), std::string::npos);
    EXPECT_NE(emitted.out.find("typedef struct mosaic_result_int32_t_int32_t"), std::string::npos);
    EXPECT_NE(emitted.out.find("typedef struct mosaic_option_Point"), std::string::npos);
    EXPECT_NE(emitted.out.find("uint8_t tag;"), std::string::npos);
    EXPECT_NE(
        emitted.out.find("mosaic_option_int32_t c_option(mosaic_option_int32_t a1)"),
        std::string::npos
    );
    EXPECT_NE(emitted.out.find("mo_a1.u.v0.f0 = a1.value;"), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_out.value = mo_ret.u.v0.f0;"), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_a1.u.v0.f0 = a1.ok;"), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_a1.u.v1.f0 = a1.err;"), std::string::npos);
    EXPECT_NE(emitted.out.find("memcpy(&mo_a1.u.v0.f0, &a1.value"), std::string::npos);

    const mir::Env env{
        .package = emitted.resolved.package,
        .typed = emitted.typed,
        .interner = emitted.interner,
    };
    std::string header;
    const auto result = emit_header(emitted.mir, env, header);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(
        header.find("mosaic_option_int32_t c_option(mosaic_option_int32_t);"),
        std::string::npos
    );
    EXPECT_NE(
        header.find("mosaic_result_int32_t_int32_t c_result(mosaic_result_int32_t_int32_t);"),
        std::string::npos
    );
    EXPECT_NE(header.find("mosaic_option_Point c_point(mosaic_option_Point);"), std::string::npos);
}

TEST(Emit, HeaderDescribesExports) {
    const Emitted emitted(
        "@export(\"c_add\") pub fn add(a: i32, b: i32) -> i32 { return a + b; }\n"
        "@export(\"c_text\") pub fn text(s: string_view) -> usize { return s.len(); }\n"
        "@export(\"c_name\") pub fn name(s: c_string_view) -> c_string_view { return s; }\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {}
        }
    );

    ASSERT_TRUE(emitted.result.has_value());

    const mir::Env env{
        .package = emitted.resolved.package,
        .typed = emitted.typed,
        .interner = emitted.interner
    };
    std::string header;
    const auto result = emit_header(emitted.mir, env, header);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(header.find("int32_t c_add(int32_t, int32_t);"), std::string::npos);
    EXPECT_NE(header.find("uint64_t c_text(mosaic_string_view);"), std::string::npos);
    EXPECT_NE(header.find("const char* c_name(const char*);"), std::string::npos);
    EXPECT_NE(header.find("typedef struct mosaic_string_view"), std::string::npos);
    EXPECT_NE(header.find("static_assert(offsetof(mosaic_string_view, len)"), std::string::npos);
}

TEST(Emit, PackedAndAlignedStructsCarryLayoutAttributes) {
    const Emitted emitted(
        "@repr(C, packed) pub struct Packed { tag: u8; wide: u64; }\n"
        "@repr(C, align(16)) pub struct Aligned { tag: u8; wide: u64; }\n"
        "@export(\"c_packed\") pub fn get_packed(value: Packed) -> u64 { return value.wide; }\n"
        "@export(\"c_aligned\") pub fn get_aligned(value: Aligned) -> u64 { return value.wide; }\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {},
            .profile = CProfile::Extensions
        }
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("} __attribute__((packed));"), std::string::npos);
    EXPECT_NE(emitted.out.find("alignas(16) uint8_t tag;"), std::string::npos);

    const mir::Env env{
        .package = emitted.resolved.package,
        .typed = emitted.typed,
        .interner = emitted.interner
    };
    std::string header;
    const auto result = emit_header(emitted.mir, env, header, CProfile::Extensions);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(header.find("static_assert(sizeof(mosaic_Packed) == 9,"), std::string::npos);
    EXPECT_NE(header.find("static_assert(alignof(mosaic_Packed) == 1,"), std::string::npos);
    EXPECT_NE(header.find("static_assert(sizeof(mosaic_Aligned) == 16,"), std::string::npos);
    EXPECT_NE(header.find("static_assert(alignof(mosaic_Aligned) == 16,"), std::string::npos);
}

TEST(Emit, PortableProfileRejectsPackedStructs) {
    const Emitted emitted(
        "@repr(C, packed) pub struct Packed { tag: u8; wide: u64; }\n"
        "@export(\"c_packed\") pub fn get_packed(value: Packed) -> u64 { return value.wide; }\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {}
        }
    );

    ASSERT_FALSE(emitted.result.has_value());
    EXPECT_EQ(emitted.result.error().code, "E-CGEN-PROFILE");
}

}

}
