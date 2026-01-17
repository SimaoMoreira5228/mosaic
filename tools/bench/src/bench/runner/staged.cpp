#include "bench/runner/staged.hpp"

#include <expected>
#include <memory>
#include <string>
#include <utility>

#include "check/check.hpp"
#include "diagnostics.hpp"
#include "lower/lower.hpp"
#include "parser/parser.hpp"

namespace mosaic::bench {

namespace {

std::string first_error(const base::Diagnostics& diagnostics, const base::SourceMap& sources) {
    for (const base::Diagnostic& diagnostic : diagnostics.all()) {
        if (diagnostic.severity == base::Severity::Error) {
            return base::render(diagnostic, sources);
        }
    }
    return "unknown error";
}

}

std::expected<std::unique_ptr<Staged>, std::string> stage(const Corpus& corpus) {
    auto staged = std::make_unique<Staged>();
    base::Diagnostics diagnostics;

    for (const SourceText& file : corpus.files) {
        const auto added = staged->sources.add(file.path, file.text);
        if (!added) {
            return std::unexpected("corpus file rejected: " + file.path);
        }
        staged->ids.push_back(*added);
    }

    staged->asts.reserve(staged->ids.size());
    for (const base::FileId id : staged->ids) {
        staged->asts.push_back(
            front::parse(id, staged->sources.file(id).text(), staged->interner, diagnostics)
        );
    }

    if (diagnostics.has_errors()) {
        return std::unexpected(
            "corpus does not parse: " + first_error(diagnostics, staged->sources)
        );
    }

    staged->units.reserve(staged->ids.size());
    for (std::size_t i = 0; i < staged->ids.size(); ++i) {
        staged->units.push_back(sema::Unit{.file = staged->ids[i], .ast = &staged->asts[i]});
    }

    staged->resolved =
        sema::resolve_package(staged->units, staged->sources, staged->interner, diagnostics);
    if (diagnostics.has_errors()) {
        return std::unexpected(
            "corpus does not resolve: " + first_error(diagnostics, staged->sources)
        );
    }

    staged->typed = sema::check_package(staged->resolved, staged->interner, diagnostics);
    if (diagnostics.has_errors()) {
        return std::unexpected(
            "corpus does not type check: " + first_error(diagnostics, staged->sources)
        );
    }

    staged->mir = mir::lower_package(
        staged->resolved,
        staged->typed,
        staged->interner,
        diagnostics,
        staged->sources
    );
    if (diagnostics.has_errors()) {
        return std::unexpected(
            "corpus does not lower to MIR: " + first_error(diagnostics, staged->sources)
        );
    }

    return staged;
}

}
