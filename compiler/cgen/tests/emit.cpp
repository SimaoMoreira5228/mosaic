#include <gtest/gtest.h>

#include "abi/symbol.hpp"
#include "emitted.hpp"

namespace mosaic::cgen {

namespace {

std::string symbol_at(std::string_view text, std::string_view prefix) {
    const std::size_t start = text.find(prefix);
    if (start == std::string_view::npos) {
        return {};
    }

    std::size_t end = start;
    while (end < text.size()) {
        const char character = text[end];
        const bool word = (character >= '0' && character <= '9') ||
            (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
            character == '_';
        if (!word) {
            break;
        }
        ++end;
    }
    return std::string(text.substr(start, end - start));
}

bool has_unguarded(std::string_view text, std::string_view token) {
    std::vector<bool> saved;
    bool guarded = false;
    std::size_t start = 0;

    while (start <= text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(start, end - start);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
            line.remove_prefix(1);
        }

        if (line.starts_with("#if")) {
            saved.push_back(guarded);
            if (line.find("__GNUC__") != std::string_view::npos ||
                line.find("__clang__") != std::string_view::npos) {
                guarded = true;
            }
        } else if (line.starts_with("#endif")) {
            guarded = saved.back();
            saved.pop_back();
        } else if (!guarded && line.find(token) != std::string_view::npos) {
            return true;
        }

        if (end == text.size()) {
            break;
        }
        start = end + 1;
    }
    return false;
}

TEST(Emit, ProducesEntryPoint) {
    const Emitted emitted("fn main() { print(1 + 2); }\n");

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("int main(void)"), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_print_i64"), std::string::npos);
}

TEST(Emit, ExecutablesKeepFunctionsInternal) {
    const Emitted emitted(
        "fn helper(x: i32) -> i32 { return x + 1; }\n"
        "fn main() { print(helper(2)); }\n"
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("static int32_t _M1_4_main6_helper_"), std::string::npos);
    EXPECT_NE(emitted.out.find("#define MO_RT static inline"), std::string::npos);
}

Options library_options() {
    Options options;
    options.library = true;
    return options;
}

TEST(Emit, LibrariesKeepFunctionsExternal) {
    const Emitted emitted("fn helper(x: i32) -> i32 { return x + 1; }\n", library_options());

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_EQ(emitted.out.find("static int32_t _M1_4_main6_helper_"), std::string::npos);
    EXPECT_EQ(emitted.out.find("#define MO_RT static inline"), std::string::npos);
}

TEST(Emit, CheckedArithmeticTrapsWithoutGlobalLocationStores) {
    const Emitted emitted(
        "fn add(a: u64, b: u64) -> u64 { return a + b; }\n"
        "fn main() { print(add(1, 2)); }\n"
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_EQ(emitted.out.find("\n    mo_last_loc ="), std::string::npos);
}

TEST(Emit, FunctionAttributesReachDefinitions) {
    const Emitted emitted(
        "@noinline fn cold() -> i32 { return 1; }\n"
        "@used fn kept() -> i32 { return 2; }\n"
        "fn main() { print(cold()); }\n"
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("MO_NOINLINE static int32_t _M1_4_main4_cold_"), std::string::npos);
    EXPECT_NE(emitted.out.find("MO_USED static int32_t _M1_4_main4_kept_"), std::string::npos);
    EXPECT_NE(emitted.out.find("#define MO_NOINLINE"), std::string::npos);
    EXPECT_NE(emitted.out.find("#define MO_USED"), std::string::npos);
}

TEST(Emit, PortableProfileAvoidsUnguardedExtensions) {
    Options options;
    options.includes = {"stdio.h"};
    const Emitted emitted(
        "@noinline fn cold() -> i32 { return 1; }\n"
        "@used fn kept() -> i32 { return 2; }\n"
        "fn main() {\n"
        "    var value: u32 = 1;\n"
        "    let pointer = &value as raw<u32>;\n"
        "    atomic_store(pointer, 2);\n"
        "    print(atomic_load(pointer));\n"
        "    print(atomic_compare_exchange(pointer, 2, 3));\n"
        "}\n",
        options
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_FALSE(has_unguarded(emitted.out, "__attribute__"));
    EXPECT_FALSE(has_unguarded(emitted.out, "#pragma"));
    EXPECT_FALSE(has_unguarded(emitted.out, "__atomic_"));
    EXPECT_NE(emitted.out.find("#include <stdatomic.h>"), std::string::npos);
    EXPECT_NE(emitted.out.find("atomic_load_explicit("), std::string::npos);
    EXPECT_NE(emitted.out.find("atomic_compare_exchange_strong_explicit("), std::string::npos);
}

TEST(Emit, ExtensionProfileOptsIntoCompilerExtensions) {
    Options options;
    options.includes = {"stdio.h"};
    options.profile = CProfile::Extensions;
    const Emitted emitted(
        "@noinline fn cold() -> i32 { return 1; }\n"
        "@used fn kept() -> i32 { return 2; }\n"
        "fn main() {\n"
        "    var value: u32 = 1;\n"
        "    let pointer = &value as raw<u32>;\n"
        "    print(atomic_load(pointer));\n"
        "}\n",
        options
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("#define MO_NOINLINE __attribute__((noinline))"), std::string::npos);
    EXPECT_NE(emitted.out.find("#define MO_NORETURN _Noreturn"), std::string::npos);
    EXPECT_NE(emitted.out.find("#pragma GCC diagnostic push"), std::string::npos);
    EXPECT_NE(emitted.out.find("__atomic_load_n("), std::string::npos);
    EXPECT_EQ(emitted.out.find("#include <stdatomic.h>"), std::string::npos);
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
        if (!function.path.starts_with("_M")) {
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
    EXPECT_NE(emitted.out.find("_M1_4_main2_id_"), std::string::npos);
    const std::size_t first = emitted.out.find("_M1_4_main2_id_");
    ASSERT_NE(first, std::string::npos);
    const std::size_t second = emitted.out.find("_M1_4_main2_id_", first + 1);
    EXPECT_NE(second, std::string::npos);
}

TEST(Emit, SymbolsDemangleToModuleAndName) {
    const Emitted emitted(
        "fn helper(x: i32) -> i32 { return x + 1; }\nfn main() { print(helper(2)); }\n"
    );

    ASSERT_TRUE(emitted.result.has_value());
    const std::string symbol = symbol_at(emitted.out, "_M1_4_main6_helper_");
    ASSERT_FALSE(symbol.empty());

    const std::optional<DemangledSymbol> demangled = demangle_symbol(symbol);
    ASSERT_TRUE(demangled.has_value());
    EXPECT_EQ(demangled->module, "main");
    EXPECT_EQ(demangled->name, "helper");
    ASSERT_TRUE(demangled->signature_hash.has_value());
    ASSERT_TRUE(demangled->substitution_hash.has_value());
    EXPECT_EQ(demangled->signature_hash->size(), 16U);
    EXPECT_EQ(demangled->substitution_hash->size(), 16U);

    const std::string expected =
        "_M1_4_main6_helper_" + *demangled->signature_hash + "_" + *demangled->substitution_hash;
    EXPECT_EQ(symbol, expected);
}

TEST(Emit, ExportedNamesAreNotMangled) {
    const Emitted emitted(
        "@export(\"c_add\") pub fn add(a: i32, b: i32) -> i32 { return a + b; }\n"
        "@export(\"c_same\") pub fn same() -> i32 { return 1; }\n"
        "fn main() { print(add(1, 2)); print(same()); }\n"
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("int32_t c_add(int32_t"), std::string::npos);
    EXPECT_NE(emitted.out.find("int32_t c_same(void)"), std::string::npos);
    EXPECT_NE(emitted.out.find("_M1_4_main3_add_"), std::string::npos);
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
    EXPECT_NE(util_module->text.find("int32_t _M1_4_util6_answer_"), std::string::npos);
    EXPECT_EQ(util_module->text.find("static int32_t _M1_4_util6_answer_"), std::string::npos);
    EXPECT_EQ(main_module->text.find("int32_t _M1_4_util6_answer_"), std::string::npos);
    EXPECT_EQ(util_module->text.find("int main(void)"), std::string::npos);
    EXPECT_EQ(main_module->text.find("#include \"shared.h\""), 0U);
    EXPECT_EQ(util_module->text.find("#include \"shared.h\""), 0U);

    EXPECT_NE(emitted.split.header.find("#include <stdint.h>"), std::string::npos);
    EXPECT_NE(emitted.split.header.find("int32_t _M1_4_util6_answer_"), std::string::npos);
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

    const auto symbol_of = [](const ModuleC& module, std::string_view prefix) {
        return symbol_at(module.text, prefix);
    };

    std::string dotted;
    std::string flat;
    for (const ModuleC& module : emitted.split.modules) {
        if (module.path == "util.io") {
            dotted = symbol_of(module, "_M2_4_util2_io6_answer_");
        } else if (module.path == "util_io") {
            flat = symbol_of(module, "_M1_7_util_io6_answer_");
        }
    }

    EXPECT_FALSE(dotted.empty());
    EXPECT_FALSE(flat.empty());
    EXPECT_NE(dotted, flat);

    const std::optional<DemangledSymbol> dotted_name = demangle_symbol(dotted);
    ASSERT_TRUE(dotted_name.has_value());
    EXPECT_EQ(dotted_name->module, "util::io");
    EXPECT_EQ(dotted_name->name, "answer");

    const std::optional<DemangledSymbol> flat_name = demangle_symbol(flat);
    ASSERT_TRUE(flat_name.has_value());
    EXPECT_EQ(flat_name->module, "util_io");
    EXPECT_EQ(flat_name->name, "answer");
}

TEST(Emit, DemangleAcceptsNamesWithDigitsAndUnderscores) {
    const Emitted emitted(
        "fn helper_2x(a: i32) -> i32 { return a; }\nfn main() { print(helper_2x(1)); }\n"
    );

    ASSERT_TRUE(emitted.result.has_value());
    const std::string symbol = symbol_at(emitted.out, "_M1_4_main9_helper_2x_");
    ASSERT_FALSE(symbol.empty());

    const std::optional<DemangledSymbol> demangled = demangle_symbol(symbol);
    ASSERT_TRUE(demangled.has_value());
    EXPECT_EQ(demangled->module, "main");
    EXPECT_EQ(demangled->name, "helper_2x");
}

TEST(Emit, ZeroArrayRepeatLowersToMemset) {
    const Emitted emitted(
        "fn main() {\n"
        "    let zeros: u8[128] = [0u8; 128];\n"
        "    print(zeros[0]);\n"
        "}\n"
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("memset(&l1, 0, 128);"), std::string::npos);
    EXPECT_EQ(emitted.out.find("mo_repeat_index"), std::string::npos);
}

TEST(Emit, NonZeroArrayRepeatFillsWithASnapshot) {
    const Emitted emitted(
        "fn main() {\n"
        "    let values: u32[4] = [7u32; 4];\n"
        "    print(values[1]);\n"
        "}\n"
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("uint32_t mo_repeat_value = UINT32_C(7);"), std::string::npos);
    EXPECT_NE(emitted.out.find("UINT64_C(4)"), std::string::npos);
    EXPECT_NE(emitted.out.find(".v[mo_repeat_index] = mo_repeat_value;"), std::string::npos);
}

TEST(Emit, CStringViewFromRawScansWithStrlen) {
    const Emitted emitted(
        "fn main() {\n"
        "    var data: c_char[3] = [104, 105, 0];\n"
        "    let view = unsafe { c_string_view_from_raw(&raw mut data[0]) };\n"
        "    print(view.len());\n"
        "    print(c_string_view_as_raw(view) == &raw mut data[0]);\n"
        "}\n"
    );

    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_NE(emitted.out.find("strlen((const char*)"), std::string::npos);
    EXPECT_NE(emitted.out.find(").ptr"), std::string::npos);
}

TEST(Emit, ConcurrencyRuntimeIsOmittedWithoutThreads) {
    const Emitted emitted("fn main() { print(1); }\n");
    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_EQ(emitted.out.find("#include <pthread.h>"), std::string::npos);
    EXPECT_EQ(emitted.out.find("#include <windows.h>"), std::string::npos);
    EXPECT_EQ(emitted.out.find("mo_thread_spawn"), std::string::npos);
    EXPECT_EQ(emitted.out.find("mo_channel_create"), std::string::npos);
}

TEST(Emit, AtomicsDoNotPullInTheConcurrencyRuntime) {
    const Emitted emitted(
        "fn main() {\n"
        "    var value: u32 = 1;\n"
        "    let pointer = &value as raw<u32>;\n"
        "    atomic_store(pointer, 2);\n"
        "    print(atomic_load(pointer));\n"
        "}\n"
    );
    ASSERT_TRUE(emitted.result.has_value());
    EXPECT_EQ(emitted.out.find("#include <pthread.h>"), std::string::npos);
    EXPECT_EQ(emitted.out.find("mo_thread_spawn"), std::string::npos);
    EXPECT_NE(emitted.out.find("#include <stdatomic.h>"), std::string::npos);
}

TEST(Emit, DemangleRejectsMalformedSymbols) {
    EXPECT_FALSE(demangle_symbol("").has_value());
    EXPECT_FALSE(demangle_symbol("mo_main_helper_dead_beef").has_value());
    EXPECT_FALSE(demangle_symbol("_M").has_value());
    EXPECT_FALSE(demangle_symbol("_M1").has_value());
    EXPECT_FALSE(demangle_symbol("_M1_").has_value());
    EXPECT_FALSE(demangle_symbol("_M1_4_main").has_value());
    EXPECT_FALSE(demangle_symbol("_M2_4_util6_answer_dead_beef").has_value());
    EXPECT_FALSE(demangle_symbol("_M1_4_main6_helper_nothex_nothex").has_value());
}

}

}
