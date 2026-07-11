#include "check.hpp"

#include <span>
#include <string>

#include "analyze/analyzer.hpp"
#include "validate/validate.hpp"

namespace mosaic::own {

namespace {

base::Span validation_span(const mir::Body& body, const ValidationError& error) {
    const mir::BasicBlock& block = body.blocks[error.block];
    const std::span<const mir::Statement> statements = body.statements_of(block);

    if (error.statement < statements.size()) {
        return statements[error.statement].span;
    }
    return block.terminator.span;
}

}

Outcome
check(const mir::Mir& mir, const mir::Env& env, base::Diagnostics& diagnostics, Options options) {
    Outcome outcome;
    Analyzer analyzer(env, diagnostics);

    for (const mir::Body& body : mir.bodies) {
        if (body.has_errors) {
            continue;
        }

        ++outcome.bodies;
        const bool clean = analyzer.run(body);
        if (!clean) {
            ++outcome.rejected;
            continue;
        }

        if (!options.validate) {
            continue;
        }

        for (const ValidationError& error : validate(body, env.typed, analyzer.facts())) {
            ++outcome.invalid;
            diagnostics.error(
                code::internal,
                env.package.units[body.unit].file,
                validation_span(body, error),
                "ownership validator rejected the analysis: " + error.message
            );
        }
    }
    return outcome;
}

}
