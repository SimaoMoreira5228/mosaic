#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ast/dump.hpp"
#include "check/check.hpp"
#include "diagnostics.hpp"
#include "dump/dump.hpp"
#include "format.hpp"
#include "interner.hpp"
#include "lexer/lexer.hpp"
#include "lower/lower.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "source_map.hpp"
#include "verify/verify.hpp"

namespace {

constexpr int exit_ok = 0;
constexpr int exit_failure = 1;
constexpr int exit_usage = 2;

bool verify_failed = false;

int usage() {
    std::cerr << "usage: mosaic <lex|parse> <file.mos>\n       mosaic check <file.mos>...\n"
              << "       mosaic fmt [--check] <file.mos|->...\n"
              << "       mosaic emit-mir [--verify] <file.mos>...\n";
    return exit_usage;
}

bool read_file(const std::string& path, std::string& contents) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    contents.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    return !stream.bad();
}

std::optional<mosaic::base::FileId>
load_source(const std::string& path, mosaic::base::SourceMap& sources) {
    std::string contents;
    if (!read_file(path, contents)) {
        std::cerr << "error: cannot read " << path << '\n';
        return std::nullopt;
    }

    const auto added = sources.add(path, std::move(contents));
    if (!added) {
        std::cerr << "error: " << path << " is too large or is not valid UTF-8\n";
        return std::nullopt;
    }

    return *added;
}

int lex_command(const std::string& path) {
    mosaic::base::SourceMap sources;
    const auto added = load_source(path, sources);
    if (!added) {
        return exit_failure;
    }

    const mosaic::base::SourceFile& file = sources.file(*added);
    mosaic::base::Diagnostics diagnostics;
    const auto tokens = mosaic::front::tokenize(*added, file.text(), diagnostics);

    for (const auto& token : tokens) {
        const auto where = file.line_column(token.start);
        std::cout << where.line << ':' << where.byte_column << '\t'
                  << mosaic::front::token_kind_name(token.kind) << '\t' << file.slice(token.span())
                  << '\n';
    }

    for (const auto& diagnostic : diagnostics.all()) {
        std::cerr << mosaic::base::render(diagnostic, sources);
    }
    return diagnostics.has_errors() ? exit_failure : exit_ok;
}

int parse_command(const std::string& path) {
    mosaic::base::SourceMap sources;
    const auto added = load_source(path, sources);
    if (!added) {
        return exit_failure;
    }

    const mosaic::base::SourceFile& file = sources.file(*added);
    mosaic::base::Diagnostics diagnostics;
    mosaic::base::Interner interner;
    const mosaic::front::Ast ast = mosaic::front::parse(*added, file.text(), interner, diagnostics);

    for (const auto& diagnostic : diagnostics.all()) {
        std::cerr << mosaic::base::render(diagnostic, sources);
    }

    if (diagnostics.has_errors()) {
        return exit_failure;
    }

    std::cout << mosaic::front::dump(ast, interner);
    return exit_ok;
}

void emit_mir_output(
    const mosaic::sema::Resolved& resolved,
    const mosaic::sema::Typed& typed,
    mosaic::base::Interner& interner,
    mosaic::base::Diagnostics& diagnostics,
    const mosaic::base::SourceMap& sources,
    bool verify_mir
) {
    const mosaic::mir::Mir mir =
        mosaic::mir::lower_package(resolved, typed, interner, diagnostics, sources);
    if (diagnostics.has_errors()) {
        return;
    }

    const mosaic::mir::Env env{.package = resolved.package, .typed = typed, .interner = interner};
    if (verify_mir) {
        for (const mosaic::mir::Body& body : mir.bodies) {
            for (const auto& error : mosaic::mir::verify(body, env)) {
                std::cerr << "mir verify: " << mosaic::mir::render(error, body, env) << '\n';
                verify_failed = true;
            }
        }
    }

    std::cout << mosaic::mir::dump(mir, env);
}

int check_command(
    const std::vector<std::string>& paths,
    bool emit_mir = false,
    bool verify_mir = false
) {
    mosaic::base::SourceMap sources;
    mosaic::base::Diagnostics diagnostics;
    mosaic::base::Interner interner;
    std::vector<mosaic::front::Ast> asts;
    std::vector<mosaic::base::FileId> files;

    for (const std::string& path : paths) {
        const auto added = load_source(path, sources);
        if (!added) {
            return exit_failure;
        }

        files.push_back(*added);
        asts.push_back(
            mosaic::front::parse(*added, sources.file(*added).text(), interner, diagnostics)
        );
    }

    if (!diagnostics.has_errors()) {
        std::vector<mosaic::sema::Unit> units;
        units.reserve(asts.size());
        for (std::size_t i = 0; i < asts.size(); ++i) {
            units.push_back(mosaic::sema::Unit{.file = files[i], .ast = &asts[i]});
        }

        const mosaic::sema::Resolved resolved =
            mosaic::sema::resolve_package(units, sources, interner, diagnostics);

        if (!diagnostics.has_errors()) {
            const mosaic::sema::Typed typed =
                mosaic::sema::check_package(resolved, interner, diagnostics);

            if (emit_mir && !diagnostics.has_errors()) {
                emit_mir_output(resolved, typed, interner, diagnostics, sources, verify_mir);
            }
        }
    }

    for (const auto& diagnostic : diagnostics.all()) {
        std::cerr << mosaic::base::render(diagnostic, sources);
    }
    return diagnostics.has_errors() || verify_failed ? exit_failure : exit_ok;
}

bool write_file(const std::string& path, const std::string& contents) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }

    stream << contents;
    return stream.good();
}

enum class FmtOutcome : std::uint8_t {
    Unchanged,
    Changed,
    Failed,
};

FmtOutcome format_path(const std::string& path, bool check) {
    mosaic::base::SourceMap sources;
    std::string contents;

    if (path == "-") {
        contents.assign(std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>());
    } else if (!read_file(path, contents)) {
        std::cerr << "error: cannot read " << path << '\n';
        return FmtOutcome::Failed;
    }

    const std::string original = contents;
    const auto added = sources.add(path, std::move(contents));
    if (!added) {
        std::cerr << "error: " << path << " is too large or is not valid UTF-8\n";
        return FmtOutcome::Failed;
    }

    mosaic::base::Diagnostics diagnostics;
    const auto formatted =
        mosaic::fmt::format_source(*added, sources.file(*added).text(), diagnostics);

    for (const auto& diagnostic : diagnostics.all()) {
        std::cerr << mosaic::base::render(diagnostic, sources);
    }

    if (!formatted) {
        std::cerr << "error: " << path << ": "
                  << mosaic::fmt::format_error_message(formatted.error()) << '\n';
        return FmtOutcome::Failed;
    }

    if (path == "-") {
        std::cout << *formatted;
        return FmtOutcome::Unchanged;
    }

    if (*formatted == original) {
        return FmtOutcome::Unchanged;
    }

    if (check) {
        std::cout << path << '\n';
        return FmtOutcome::Changed;
    }

    if (!write_file(path, *formatted)) {
        std::cerr << "error: cannot write " << path << '\n';
        return FmtOutcome::Failed;
    }
    return FmtOutcome::Changed;
}

int fmt_command(const std::vector<std::string>& arguments) {
    bool check = false;
    std::vector<std::string> paths;

    for (const std::string& argument : arguments) {
        if (argument == "--check") {
            check = true;
        } else {
            paths.push_back(argument);
        }
    }

    if (paths.empty()) {
        return usage();
    }

    bool failed = false;
    bool differs = false;
    for (const std::string& path : paths) {
        const FmtOutcome outcome = format_path(path, check);
        failed = failed || outcome == FmtOutcome::Failed;
        differs = differs || outcome == FmtOutcome::Changed;
    }

    if (failed || (check && differs)) {
        return exit_failure;
    }
    return exit_ok;
}

}

int main(int argc, char** argv) {
    if (argc < 3) {
        return usage();
    }

    const std::string_view command = argv[1];
    if (command == "check") {
        return check_command(std::vector<std::string>(argv + 2, argv + argc));
    }
    if (command == "emit-mir") {
        bool verify_flag = false;
        std::vector<std::string> paths;
        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "--verify") {
                verify_flag = true;
            } else {
                paths.emplace_back(argument);
            }
        }
        return paths.empty() ? usage() : check_command(paths, true, verify_flag);
    }
    if (command == "fmt") {
        return fmt_command(std::vector<std::string>(argv + 2, argv + argc));
    }

    if (argc != 3) {
        return usage();
    }
    if (command == "lex") {
        return lex_command(argv[2]);
    }
    if (command == "parse") {
        return parse_command(argv[2]);
    }
    return usage();
}
