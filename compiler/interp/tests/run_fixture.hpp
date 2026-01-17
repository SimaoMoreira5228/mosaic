#pragma once

#include <gtest/gtest.h>

#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "check.hpp"
#include "check/check.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "ir/env.hpp"
#include "lower/lower.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "run.hpp"
#include "source_map.hpp"

namespace mosaic::interp {

class Executed {
  public:
    explicit Executed(std::string text, Options options = {}, bool require_clean = true) {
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

        compiled = !diagnostics.has_errors();
        if (require_clean && !compiled) {
            return;
        }

        std::ostringstream out_stream;
        std::ostringstream err_stream;
        outcome =
            run_main(mir, env, sources, options, Streams{.out = out_stream, .err = err_stream});
        out = out_stream.str();
        err = err_stream.str();
        ran = true;
    }

    [[nodiscard]] std::string codes() const {
        std::string joined;
        for (const base::Diagnostic& diagnostic : diagnostics.all()) {
            joined += std::string(diagnostic.code) + " ";
        }
        return joined;
    }

    base::SourceMap sources;
    base::Interner interner;
    base::Diagnostics diagnostics;
    front::Ast ast;
    sema::Resolved resolved;
    sema::Typed typed;
    mir::Mir mir;
    Outcome outcome;
    std::string out;
    std::string err;
    bool compiled = false;
    bool ran = false;
};

[[nodiscard]] inline Executed run_text(std::string text, Options options = {}) {
    return Executed(std::move(text), options);
}

}
