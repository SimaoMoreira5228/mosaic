#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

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
        const auto added = sources.add("main.mos", "module main;\n" + std::move(text));
        ast = front::parse(*added, sources.file(*added).text(), interner, diagnostics);

        const std::vector<sema::Unit> units = {sema::Unit{.file = *added, .ast = &ast}};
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
    }

    base::SourceMap sources;
    base::Interner interner;
    base::Diagnostics diagnostics;
    front::Ast ast;
    sema::Resolved resolved;
    sema::Typed typed;
    mir::Mir mir;
    std::string out;
    std::string second;
    std::expected<void, Error> result = std::unexpected(Error{});
    bool stable = false;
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
        Options{.library = true, .includes = {}}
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
    EXPECT_NE(emitted.out.find("_id("), std::string::npos);
    EXPECT_NE(emitted.out.find("mo_f2_id"), std::string::npos);
}

}
