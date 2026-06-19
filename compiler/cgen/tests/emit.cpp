#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "abi/abi.hpp"
#include "check.hpp"
#include "check/check.hpp"
#include "diagnostics.hpp"
#include "emit.hpp"
#include "interner.hpp"
#include "ir/env.hpp"
#include "lower/lower.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "source_map.hpp"

namespace mosaic::cgen {

namespace {

class Emitted {
  public:
    explicit Emitted(std::string text, Options options = {}) {
        std::vector<std::pair<std::string, std::string>> files;
        files.emplace_back("main.mos", "module main;\n" + std::move(text));
        build(std::move(files), options);
    }

    explicit Emitted(std::vector<std::pair<std::string, std::string>> files, Options options = {}) {
        build(std::move(files), options);
    }

    base::SourceMap sources;
    base::Interner interner;
    base::Diagnostics diagnostics;
    std::vector<front::Ast> asts;
    sema::Resolved resolved;
    sema::Typed typed;
    mir::Mir mir;
    std::string out;
    std::string second;
    SplitC split;
    std::expected<void, Error> result = std::unexpected(Error{});
    bool stable = false;

  private:
    void build(std::vector<std::pair<std::string, std::string>> files, const Options& options) {
        std::vector<sema::Unit> units;
        units.reserve(files.size());
        asts.reserve(files.size());

        for (auto& [path, text] : files) {
            const auto added = sources.add(path, std::move(text));
            if (!added) {
                return;
            }
            asts.push_back(
                front::parse(*added, sources.file(*added).text(), interner, diagnostics)
            );
            units.push_back(sema::Unit{.file = *added, .ast = &asts.back()});
        }

        resolved = sema::resolve_package(units, sources, interner, diagnostics);
        if (!diagnostics.has_errors()) {
            typed = sema::check_package(resolved, interner, diagnostics);
        }
        if (!diagnostics.has_errors()) {
            mir = mir::lower_package(resolved, typed, interner, diagnostics, sources);
        }

        const mir::Env env{.package = resolved.package, .typed = typed, .interner = interner};
        if (!diagnostics.has_errors()) {
            static_cast<void>(own::check(mir, env, diagnostics, own::Options{}));
        }
        if (diagnostics.has_errors()) {
            return;
        }

        result = emit_c(mir, env, sources, options, out);
        const auto again = emit_c(mir, env, sources, options, second);
        stable = again.has_value() == result.has_value() && out == second;

        if (result.has_value()) {
            static_cast<void>(emit_c_modules(mir, env, sources, options, split));
        }
    }
};

}

TEST(Emit, ProducesEntryPoint) {
    const Emitted emitted("fn main() { print(1 + 2); }\n");

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("int main(void)"), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_print_i64"), std::string::npos);
}

TEST(Emit, IsDeterministic) {
    const Emitted emitted("fn id<T>(x: T) -> T { return x; }\nfn main() { print(id(3)); }\n");

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_TRUE(emitted.stable);
}

TEST(Emit, MissingMainIsAnError) {
    const Emitted emitted("fn helper() { }\n");

    ASSERT_FALSE(emitted.result.has_value());
    EXPECT_EQ(emitted.result.error().code, "E-CGEN-NO-MAIN");
}

TEST(Emit, LibraryModeEmitsConcreteFunctions) {
    const Emitted emitted(
        "fn helper() -> i32 { return 4; }\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {}
        }
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_EQ(emitted.out.find("int main(void)"), std::string::npos);
    EXPECT_NE(emitted.out.find("helper"), std::string::npos);
}

TEST(Emit, GenericsGetDistinctSymbols) {
    const Emitted emitted(
        "fn id<T>(x: T) -> T { return x; }\nfn main() { print(id(3)); print(id(2.5)); }\n"
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("_id_"), std::string::npos);
    const std::size_t first = emitted.out.find("mo_main_id_");
    ASSERT_NE(first, std::string::npos);
    const std::size_t second = emitted.out.find("mo_main_id_", first + 1);
    EXPECT_NE(second, std::string::npos);
}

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
    EXPECT_NE(emitted.out.find("mo_main_add_"), std::string::npos);
    EXPECT_NE(emitted.out.find("(mo_a1, mo_a2);"), std::string::npos);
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

TEST(Emit, SplitUnitsFollowModules) {
    const Emitted emitted(
        {
            {"main.mos", "module main;\nimport util;\nfn main() { print(util.answer()); }\n"},
            {"util.mos", "module util;\npub fn answer() -> i32 { return 7; }\n"},
        },
        Options{}
    );

    ASSERT_TRUE(emitted.result.has_value());
    ASSERT_EQ(emitted.split.modules.size(), 2U);

    const ModuleC* main_module = nullptr;
    const ModuleC* util_module = nullptr;
    for (const ModuleC& module : emitted.split.modules) {
        if (module.path == "main") {
            main_module = &module;
        } else if (module.path == "util") {
            util_module = &module;
        }
    }

    ASSERT_NE(main_module, nullptr);
    ASSERT_NE(util_module, nullptr);
    EXPECT_NE(main_module->text.find("int main(void)"), std::string::npos);
    EXPECT_NE(util_module->text.find("int32_t mo_util_answer_"), std::string::npos);
    EXPECT_EQ(util_module->text.find("static int32_t mo_util_answer_"), std::string::npos);
    EXPECT_EQ(main_module->text.find("int32_t mo_util_answer_"), std::string::npos);
    EXPECT_EQ(util_module->text.find("int main(void)"), std::string::npos);
    EXPECT_EQ(main_module->text.find("#include \"shared.h\""), 0U);
    EXPECT_EQ(util_module->text.find("#include \"shared.h\""), 0U);

    EXPECT_NE(emitted.split.header.find("#include <stdint.h>"), std::string::npos);
    EXPECT_NE(emitted.split.header.find("int32_t mo_util_answer_"), std::string::npos);
    EXPECT_EQ(emitted.split.header.find("int main(void)"), std::string::npos);
    EXPECT_EQ(emitted.split.header.find("uint32_t mo_last_loc = 0;"), std::string::npos);
    EXPECT_NE(emitted.split.header.find("extern uint32_t mo_last_loc;"), std::string::npos);

    EXPECT_EQ(emitted.split.shared.find("#include \"shared.h\""), 0U);
    EXPECT_NE(emitted.split.shared.find("uint32_t mo_last_loc = 0;"), std::string::npos);
    EXPECT_EQ(emitted.split.shared.find("int main(void)"), std::string::npos);

    const mir::Env env{
        .package = emitted.resolved.package,
        .typed = emitted.typed,
        .interner = emitted.interner
    };
    SplitC again;
    const auto second = emit_c_modules(emitted.mir, env, emitted.sources, Options{}, again);
    ASSERT_TRUE(second.has_value());
    ASSERT_EQ(again.modules.size(), emitted.split.modules.size());
    EXPECT_EQ(again.header, emitted.split.header);
    EXPECT_EQ(again.shared, emitted.split.shared);
    for (std::size_t index = 0; index < again.modules.size(); ++index) {
        EXPECT_EQ(again.modules[index].path, emitted.split.modules[index].path);
        EXPECT_EQ(again.modules[index].text, emitted.split.modules[index].text);
    }
}

TEST(Emit, SplitHeaderCarriesExportPrototypes) {
    const Emitted emitted(
        "@export(\"c_add\") pub fn add(a: i32, b: i32) -> i32 { return a + b; }\n"
        "fn main() { print(add(1, 2)); }\n"
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.split.header.find("int32_t c_add(int32_t, int32_t);"), std::string::npos);
    EXPECT_EQ(emitted.split.exports.find("#include \"shared.h\""), 0U);
}

TEST(Emit, StateAbiAppearsInMonolithicAndSplit) {
    const Emitted emitted(
        "@repr(C)\n@state\npub struct Counter { value: i64; }\n"
        "@export(\"step\") pub fn step(state: &mut Counter) -> i64 {\n"
        "    state.value = state.value + 1;\n"
        "    return state.value;\n"
        "}\n",
        Options{
            .library = true,
            .includes = {},
            .accessor_decls = {},
            .accessors = {},
            .layouts = {TypeLayout{
                .module = "main",
                .type = "Counter",
                .hash = "deadbeef",
                .reloadable = true,
            }},
        }
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("uint64_t mosaic_state_size(void) {"), std::string::npos);
    EXPECT_NE(emitted.out.find("const char* mosaic_state_type(void) {"), std::string::npos);
    EXPECT_NE(emitted.out.find("const char* mosaic_state_hash(void) {"), std::string::npos);
    EXPECT_NE(emitted.out.find("void mosaic_state_init(void* state) {"), std::string::npos);
    EXPECT_NE(emitted.out.find("return \"Counter\";"), std::string::npos);
    EXPECT_NE(emitted.out.find("return \"deadbeef\";"), std::string::npos);
    EXPECT_NE(emitted.out.find("memset(state, 0, sizeof("), std::string::npos);

    EXPECT_NE(emitted.split.header.find("uint64_t mosaic_state_size(void);"), std::string::npos);
    EXPECT_NE(emitted.split.header.find("void mosaic_state_init(void* state);"), std::string::npos);
    EXPECT_NE(emitted.split.shared.find("uint64_t mosaic_state_size(void) {"), std::string::npos);
    EXPECT_NE(emitted.split.shared.find("return \"deadbeef\";"), std::string::npos);

    const mir::Env env{
        .package = emitted.resolved.package,
        .typed = emitted.typed,
        .interner = emitted.interner
    };
    std::string header;
    const auto result = emit_header(emitted.mir, env, header);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(header.find("uint64_t mosaic_state_size(void);"), std::string::npos);
    EXPECT_NE(header.find("const char* mosaic_state_hash(void);"), std::string::npos);
}

TEST(Emit, SymbolsDistinguishDottedAndFlatModules) {
    const Emitted emitted(
        {
            {"main.mos",
             "module main;\nimport util.io;\nimport util_io;\nfn main() { print(io.answer() + "
             "util_io.answer()); }\n"},
            {"io.mos", "module util.io;\npub fn answer() -> i32 { return 1; }\n"},
            {"flat.mos", "module util_io;\npub fn answer() -> i32 { return 2; }\n"},
        },
        Options{}
    );

    ASSERT_TRUE(emitted.result.has_value());

    const auto symbol_of = [](const ModuleC& module) {
        constexpr std::string_view prefix = "mo_util_io_answer_";
        const std::size_t at = module.text.find(prefix);
        if (at == std::string::npos) {
            return std::string{};
        }
        return module.text.substr(at, prefix.size() + 16);
    };

    std::string dotted;
    std::string flat;
    for (const ModuleC& module : emitted.split.modules) {
        if (module.path == "util.io") {
            dotted = symbol_of(module);
        } else if (module.path == "util_io") {
            flat = symbol_of(module);
        }
    }

    EXPECT_FALSE(dotted.empty());
    EXPECT_FALSE(flat.empty());
    EXPECT_NE(dotted, flat);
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
            .layouts = {}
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
    const auto result = emit_header(emitted.mir, env, header);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(header.find("static_assert(sizeof(mosaic_Packed) == 9,"), std::string::npos);
    EXPECT_NE(header.find("static_assert(alignof(mosaic_Packed) == 1,"), std::string::npos);
    EXPECT_NE(header.find("static_assert(sizeof(mosaic_Aligned) == 16,"), std::string::npos);
    EXPECT_NE(header.find("static_assert(alignof(mosaic_Aligned) == 16,"), std::string::npos);
}

}
