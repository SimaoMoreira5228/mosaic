#pragma once

#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "check/check.hpp"
#include "diagnostics.hpp"
#include "dump/dump.hpp"
#include "interner.hpp"
#include "ir/env.hpp"
#include "lower/lower.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "source_map.hpp"
#include "verify/verify.hpp"

namespace mosaic::mir {

class Lowered {
  public:
    explicit Lowered(std::string text) {
        const auto added = sources.add("main.mos", std::move(text));
        ast = front::parse(*added, sources.file(*added).text(), interner, diagnostics);
        parse_errors = diagnostics.error_count();

        const std::vector<sema::Unit> units = {sema::Unit{.file = *added, .ast = &ast}};
        resolved = sema::resolve_package(units, sources, interner, diagnostics);
        if (diagnostics.has_errors()) {
            return;
        }

        typed = sema::check_package(resolved, interner, diagnostics);
        if (diagnostics.has_errors()) {
            return;
        }

        mir = lower_package(resolved, typed, interner, diagnostics, sources);
    }

    [[nodiscard]] Env env() const {
        return Env{.package = resolved.package, .typed = typed, .interner = interner};
    }

    [[nodiscard]] std::vector<std::string> codes() const {
        std::vector<std::string> result;
        for (const base::Diagnostic& diagnostic : diagnostics.all()) {
            if (diagnostic.severity == base::Severity::Error) {
                result.emplace_back(diagnostic.code);
            }
        }
        return result;
    }

    [[nodiscard]] const Body* find(std::string_view name) const {
        for (const Body& body : mir.bodies) {
            if (interner.resolve(body.name) == name) {
                return &body;
            }
        }
        return nullptr;
    }

    [[nodiscard]] std::string text(std::string_view name) const {
        const Body* body = find(name);
        return body != nullptr ? dump(*body, env()) : std::string("<missing>");
    }

    [[nodiscard]] std::vector<std::string> problems() const {
        std::vector<std::string> result;
        for (const Body& body : mir.bodies) {
            for (const VerifyError& error : verify(body, env())) {
                result.push_back(render(error, body, env()));
            }
        }
        return result;
    }

    [[nodiscard]] static std::size_t count(const std::string& text, std::string_view needle) {
        std::size_t found = 0;
        for (std::size_t at = text.find(needle); at != std::string::npos;
             at = text.find(needle, at + 1)) {
            ++found;
        }
        return found;
    }

    [[nodiscard]] static bool has(const std::string& text, std::string_view needle) {
        return text.find(needle) != std::string::npos;
    }

    template <typename T> [[nodiscard]] static std::size_t terminators(const Body& body) {
        std::size_t total = 0;
        for (const BasicBlock& block : body.blocks) {
            total += std::holds_alternative<T>(block.terminator.data) ? 1U : 0U;
        }
        return total;
    }

    base::SourceMap sources;
    base::Interner interner;
    base::Diagnostics diagnostics;
    front::Ast ast;
    std::size_t parse_errors = 0;
    sema::Resolved resolved;
    sema::Typed typed;
    Mir mir;
};

inline void expect_valid(const Lowered& lowered) {
    EXPECT_EQ(lowered.parse_errors, 0U);
    EXPECT_TRUE(lowered.codes().empty());
    EXPECT_TRUE(lowered.problems().empty());
    for (const std::string& problem : lowered.problems()) {
        ADD_FAILURE() << problem;
    }
}

}
