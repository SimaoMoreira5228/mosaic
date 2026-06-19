#pragma once

#include <expected>
#include <string>
#include <utility>
#include <vector>

#include "abi/abi.hpp"
#include "check.hpp"
#include "check/check.hpp"
#include "diagnostics.hpp"
#include "emit.hpp"
#include "interner.hpp"
#include "ir/body.hpp"
#include "ir/env.hpp"
#include "lower/lower.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "source_map.hpp"

namespace mosaic::cgen {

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
