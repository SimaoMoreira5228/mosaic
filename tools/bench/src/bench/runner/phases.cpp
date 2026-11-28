#include "bench/runner/phases.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ast/ast.hpp"
#include "bench/runner/digest.hpp"
#include "check.hpp"
#include "check/check.hpp"
#include "diagnostics.hpp"
#include "emit.hpp"
#include "format.hpp"
#include "interner.hpp"
#include "lexer/lexer.hpp"
#include "lower/lower.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "types/core/typed.hpp"
#include "verify/verify.hpp"

namespace mosaic::bench {

namespace {

class LexPhase final : public Phase {
  public:
    explicit LexPhase(Staged& staged) : staged_(staged) {
    }

    [[nodiscard]] std::string_view name() const override {
        return "lex";
    }

    void run() override {
        diagnostics_ = base::Diagnostics();
        tokens_.clear();

        for (const base::FileId id : staged_.ids) {
            tokens_.push_back(front::tokenize(id, staged_.sources.file(id).text(), diagnostics_));
        }
    }

    void release() override {
        tokens_.clear();
        tokens_.shrink_to_fit();
    }

    [[nodiscard]] std::uint64_t digest() const override {
        Digest digest;
        for (const auto& file : tokens_) {
            digest.mix(file.size());
            for (const front::Token& token : file) {
                digest.mix(static_cast<std::uint64_t>(token.kind));
                digest.mix(token.start);
                digest.mix(token.length);
            }
        }
        digest.mix_diagnostics(diagnostics_);
        return digest.value();
    }

    [[nodiscard]] std::size_t errors() const override {
        return diagnostics_.error_count();
    }

  private:
    Staged& staged_;
    base::Diagnostics diagnostics_;
    std::vector<std::vector<front::Token>> tokens_;
};

class ParsePhase final : public Phase {
  public:
    explicit ParsePhase(Staged& staged) : staged_(staged) {
    }

    [[nodiscard]] std::string_view name() const override {
        return "parse";
    }

    void run() override {
        diagnostics_ = base::Diagnostics();
        asts_.clear();
        interner_ = std::make_unique<base::Interner>();
        asts_.reserve(staged_.ids.size());

        for (const base::FileId id : staged_.ids) {
            asts_.push_back(
                front::parse(id, staged_.sources.file(id).text(), *interner_, diagnostics_)
            );
        }
    }

    void release() override {
        asts_.clear();
        asts_.shrink_to_fit();
        interner_.reset();
    }

    [[nodiscard]] std::uint64_t digest() const override {
        Digest digest;
        for (const front::Ast& ast : asts_) {
            digest.mix(ast.exprs.size());
            digest.mix(ast.stmts.size());
            digest.mix(ast.types.size());
            digest.mix(ast.patterns.size());
            digest.mix(ast.items.size());
        }
        digest.mix_diagnostics(diagnostics_);
        return digest.value();
    }

    [[nodiscard]] std::size_t errors() const override {
        return diagnostics_.error_count();
    }

  private:
    Staged& staged_;
    base::Diagnostics diagnostics_;
    std::vector<front::Ast> asts_;
    std::unique_ptr<base::Interner> interner_;
};

class ResolvePhase final : public Phase {
  public:
    explicit ResolvePhase(Staged& staged) : staged_(staged) {
    }

    [[nodiscard]] std::string_view name() const override {
        return "resolve";
    }

    void run() override {
        diagnostics_ = base::Diagnostics();
        resolved_ =
            sema::resolve_package(staged_.units, staged_.sources, staged_.interner, diagnostics_);
    }

    void release() override {
        resolved_ = sema::Resolved();
    }

    [[nodiscard]] std::uint64_t digest() const override {
        Digest digest;
        for (const sema::UnitResolution& unit : resolved_.units) {
            digest.mix(unit.exprs.size());
            digest.mix(unit.types.size());
            digest.mix(unit.patterns.size());
            digest.mix(unit.locals.size());
            digest.mix(unit.bodies.size());
        }
        digest.mix_diagnostics(diagnostics_);
        return digest.value();
    }

    [[nodiscard]] std::size_t errors() const override {
        return diagnostics_.error_count();
    }

  private:
    Staged& staged_;
    base::Diagnostics diagnostics_;
    sema::Resolved resolved_;
};

class CheckPhase final : public Phase {
  public:
    explicit CheckPhase(Staged& staged) : staged_(staged) {
    }

    [[nodiscard]] std::string_view name() const override {
        return "check";
    }

    void run() override {
        diagnostics_ = base::Diagnostics();
        typed_ = sema::check_package(staged_.resolved, staged_.interner, diagnostics_);
    }

    void release() override {
        typed_ = sema::Typed();
    }

    [[nodiscard]] std::uint64_t digest() const override {
        Digest digest;
        for (const sema::UnitTypes& unit : typed_.units) {
            digest.mix(unit.exprs.size());
            for (const sema::TypeRef type : unit.exprs) {
                digest.mix(type.value);
            }
            for (const sema::TypeRef type : unit.locals) {
                digest.mix(type.value);
            }
        }
        digest.mix_diagnostics(diagnostics_);
        return digest.value();
    }

    [[nodiscard]] std::size_t errors() const override {
        return diagnostics_.error_count();
    }

  private:
    Staged& staged_;
    base::Diagnostics diagnostics_;
    sema::Typed typed_;
};

class MirPhase final : public Phase {
  public:
    explicit MirPhase(Staged& staged) : staged_(staged) {
    }

    [[nodiscard]] std::string_view name() const override {
        return "mir";
    }

    void run() override {
        diagnostics_ = base::Diagnostics();
        mir_ = mir::lower_package(
            staged_.resolved,
            staged_.typed,
            staged_.interner,
            diagnostics_,
            staged_.sources
        );
    }

    void release() override {
        mir_ = mir::Mir();
    }

    [[nodiscard]] std::uint64_t digest() const override {
        Digest digest;
        digest.mix(mir_.bodies.size());
        digest.mix_diagnostics(diagnostics_);
        return digest.value();
    }

    [[nodiscard]] std::size_t errors() const override {
        return diagnostics_.error_count();
    }

  private:
    Staged& staged_;
    base::Diagnostics diagnostics_;
    mir::Mir mir_;
};

class VerifyPhase final : public Phase {
  public:
    explicit VerifyPhase(Staged& staged) : staged_(staged) {
    }

    [[nodiscard]] std::string_view name() const override {
        return "verify";
    }

    void run() override {
        const mir::Env env{
            .package = staged_.resolved.package,
            .typed = staged_.typed,
            .interner = staged_.interner,
        };
        errors_ = mir::verify(staged_.mir, env).size();
    }

    void release() override {
    }

    [[nodiscard]] std::uint64_t digest() const override {
        Digest digest;
        digest.mix(errors_);
        return digest.value();
    }

    [[nodiscard]] std::size_t errors() const override {
        return errors_;
    }

  private:
    Staged& staged_;
    std::size_t errors_ = 0;
};

class OwnPhase final : public Phase {
  public:
    OwnPhase(Staged& staged, bool validate) : staged_(staged), validate_(validate) {
    }

    [[nodiscard]] std::string_view name() const override {
        return validate_ ? "own+validate" : "own";
    }

    void run() override {
        diagnostics_ = base::Diagnostics();

        const mir::Env env{
            .package = staged_.resolved.package,
            .typed = staged_.typed,
            .interner = staged_.interner,
        };
        outcome_ = own::check(staged_.mir, env, diagnostics_, own::Options{.validate = validate_});
    }

    void release() override {
        outcome_ = own::Outcome{};
    }

    [[nodiscard]] std::uint64_t digest() const override {
        Digest digest;
        digest.mix(outcome_.bodies);
        digest.mix(outcome_.rejected);
        digest.mix(outcome_.invalid);
        digest.mix_diagnostics(diagnostics_);
        return digest.value();
    }

    [[nodiscard]] std::size_t errors() const override {
        return diagnostics_.error_count();
    }

  private:
    Staged& staged_;
    bool validate_;
    base::Diagnostics diagnostics_;
    own::Outcome outcome_;
};

class CgenPhase final : public Phase {
  public:
    explicit CgenPhase(Staged& staged) : staged_(staged) {
    }

    [[nodiscard]] std::string_view name() const override {
        return "cgen";
    }

    void run() override {
        failures_ = 0;

        const mir::Env env{
            .package = staged_.resolved.package,
            .typed = staged_.typed,
            .interner = staged_.interner,
        };
        const auto emitted = cgen::emit_c(
            staged_.mir,
            env,
            staged_.sources,
            cgen::Options{
                .library = true,
                .includes = {},
                .accessor_decls = {},
                .accessors = {},
                .layouts = {}
            },
            output_
        );
        failures_ = emitted ? 0 : 1;
    }

    void release() override {
        output_.clear();
    }

    [[nodiscard]] std::uint64_t digest() const override {
        Digest digest;
        digest.mix_text(output_);
        digest.mix(failures_);
        return digest.value();
    }

    [[nodiscard]] std::size_t errors() const override {
        return failures_;
    }

  private:
    Staged& staged_;
    std::string output_;
    std::size_t failures_ = 0;
};

class FormatPhase final : public Phase {
  public:
    explicit FormatPhase(Staged& staged) : staged_(staged) {
    }

    [[nodiscard]] std::string_view name() const override {
        return "fmt";
    }

    void run() override {
        diagnostics_ = base::Diagnostics();
        failures_ = 0;
        outputs_.clear();
        outputs_.reserve(staged_.ids.size());

        for (const base::FileId id : staged_.ids) {
            auto formatted = fmt::format_source(id, staged_.sources.file(id).text(), diagnostics_);
            if (!formatted) {
                ++failures_;
                continue;
            }
            outputs_.push_back(std::move(*formatted));
        }
    }

    void release() override {
        outputs_.clear();
        outputs_.shrink_to_fit();
    }

    [[nodiscard]] std::uint64_t digest() const override {
        Digest digest;
        for (const std::string& output : outputs_) {
            digest.mix_text(output);
        }
        digest.mix(failures_);
        digest.mix_diagnostics(diagnostics_);
        return digest.value();
    }

    [[nodiscard]] std::size_t errors() const override {
        return diagnostics_.error_count() + failures_;
    }

  private:
    Staged& staged_;
    base::Diagnostics diagnostics_;
    std::vector<std::string> outputs_;
    std::size_t failures_ = 0;
};

}

std::vector<std::unique_ptr<Phase>> make_phases(Staged& staged) {
    std::vector<std::unique_ptr<Phase>> phases;
    phases.push_back(std::make_unique<LexPhase>(staged));
    phases.push_back(std::make_unique<ParsePhase>(staged));
    phases.push_back(std::make_unique<ResolvePhase>(staged));
    phases.push_back(std::make_unique<CheckPhase>(staged));
    phases.push_back(std::make_unique<MirPhase>(staged));
    phases.push_back(std::make_unique<VerifyPhase>(staged));
    phases.push_back(std::make_unique<OwnPhase>(staged, false));
    phases.push_back(std::make_unique<OwnPhase>(staged, true));
    phases.push_back(std::make_unique<CgenPhase>(staged));
    phases.push_back(std::make_unique<FormatPhase>(staged));
    return phases;
}

std::vector<std::string> format_outputs(const Staged& staged) {
    std::vector<std::string> outputs;
    base::Diagnostics diagnostics;

    for (const base::FileId id : staged.ids) {
        auto formatted = fmt::format_source(id, staged.sources.file(id).text(), diagnostics);
        outputs.push_back(formatted ? std::move(*formatted) : std::string());
    }
    return outputs;
}

}
