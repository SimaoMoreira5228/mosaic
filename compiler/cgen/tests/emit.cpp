#include <gtest/gtest.h>

#include "emitted.hpp"

namespace mosaic::cgen {

namespace {

TEST(Emit, ProducesEntryPoint) {
    const Emitted emitted("fn main() { print(1 + 2); }\n");

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("int main(void)"), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_print_i64"), std::string::npos);
}

TEST(Emit, LineDirectivesFollowSource) {
    const Emitted emitted(
        "fn helper(x: i32) -> i32 { return x + 1; }\n"
        "fn main() { print(helper(2)); }\n"
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("#line 2 \"main.mos\""), std::string::npos);
    EXPECT_NE(emitted.out.find("#line 3 \"main.mos\""), std::string::npos);
}

TEST(Emit, LineDirectivesEscapePaths) {
    const Emitted emitted(
        std::vector<std::pair<std::string, std::string>>{
            {"dir\\a\"b.mos", "module main;\nfn main() { print(1); }\n"}
        }
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("#line 2 \"dir\\\\a\\\"b.mos\""), std::string::npos);
}

TEST(Emit, SplitFunctionsCarryLineDirectives) {
    const Emitted emitted(
        "fn helper(x: i32) -> i32 { return x + 1; } fn main() { print(helper(2)); }\n"
    );

    ASSERT_TRUE(emitted.result.has_value());
    ASSERT_FALSE(emitted.split.functions.empty());
    std::size_t checked = 0;
    for (const ModuleC& function : emitted.split.functions) {
        if (!function.path.starts_with("mo_")) {
            continue;
        }
        ++checked;
        EXPECT_NE(function.text.find("#line 2 \"main.mos\""), std::string::npos) << function.path;
    }
    EXPECT_GE(checked, 2);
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

}

}
