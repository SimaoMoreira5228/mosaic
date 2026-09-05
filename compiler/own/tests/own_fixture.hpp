#pragma once

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "analyze/analyzer.hpp"
#include "check.hpp"
#include "check/check.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "ir/env.hpp"
#include "lower/lower.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "source_map.hpp"
#include "validate/validate.hpp"

namespace mosaic::own {

inline constexpr std::string_view prelude =
    "struct Buffer {\n"
    "    size: usize;\n"
    "    pub static fn allocate(n: usize) -> Buffer;\n"
    "    pub fn read(&self) -> usize;\n"
    "    pub fn write(&mut self, text: string_view);\n"
    "    pub fn grow(&mut self, by: usize);\n"
    "    pub fn deinit(&mut self);\n"
    "}\n"
    "struct Pair { left: Buffer; right: Buffer; }\n"
    "struct Guarded { left: Buffer; right: Buffer; pub fn drop(&mut self) {} }\n"
    "@linear struct Ticket {\n"
    "    id: i32;\n"
    "    pub static fn issue() -> Ticket;\n"
    "    pub fn redeem(self) -> i32;\n"
    "    pub fn peek(&self) -> i32;\n"
    "}\n"
    "struct Wallet { ticket: Ticket; coins: i32; }\n"
    "enum Failure { Failed }\n"
    "fn spend(t: Ticket);\n"
    "fn consume(b: Buffer);\n"
    "fn pick() -> bool;\n"
    "fn setup(b: &mut Buffer) -> Result<void, Failure>;\n";

class Program {
  public:
    explicit Program(const std::string& body) {
        const std::string text = "module ownership;\n" + std::string(prelude) + body;
        const auto added = sources.add("main.mos", text);
        ast = front::parse(*added, sources.file(*added).text(), interner, diagnostics);

        const std::vector<sema::Unit> units = {sema::Unit{.file = *added, .ast = &ast}};
        resolved = sema::resolve_package(units, sources, interner, diagnostics);
        if (diagnostics.has_errors()) {
            return;
        }

        typed = sema::check_package(resolved, interner, diagnostics);
        if (diagnostics.has_errors()) {
            return;
        }

        mir = mir::lower_package(resolved, typed, interner, diagnostics, sources);
        ready = !diagnostics.has_errors();
    }

    [[nodiscard]] mir::Env env() const {
        return mir::Env{.package = resolved.package, .typed = typed, .interner = interner};
    }

    [[nodiscard]] const mir::Body* find(std::string_view name) const {
        for (const mir::Body& body : mir.bodies) {
            if (interner.resolve(body.name) == name) {
                return &body;
            }
        }
        return nullptr;
    }

    [[nodiscard]] std::vector<std::string> codes(std::string_view function) const {
        const mir::Body* body = find(function);
        std::vector<std::string> result;
        if (body == nullptr) {
            return result;
        }

        base::Diagnostics own_diagnostics;
        Analyzer analyzer(env(), own_diagnostics);
        static_cast<void>(analyzer.run(*body));

        for (const base::Diagnostic& diagnostic : own_diagnostics.all()) {
            if (diagnostic.severity == base::Severity::Error) {
                result.emplace_back(diagnostic.code);
            }
        }
        return result;
    }

    base::SourceMap sources;
    base::Interner interner;
    base::Diagnostics diagnostics;
    front::Ast ast;
    sema::Resolved resolved;
    sema::Typed typed;
    mir::Mir mir;
    bool ready = false;
};

struct Analyzed {
    Analyzed(const Program& program, std::string_view function) :
        body(program.find(function)), analyzer(program.env(), diagnostics) {
        clean = body != nullptr && analyzer.run(*body);
    }

    const mir::Body* body = nullptr;
    base::Diagnostics diagnostics;
    Analyzer analyzer;
    bool clean = false;
};

[[nodiscard]] inline bool has_code(const std::vector<std::string>& codes, std::string_view code) {
    return std::ranges::find(codes, code) != codes.end();
}

}
