#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ast/dump.hpp"
#include "check.hpp"
#include "check/check.hpp"
#include "diagnostics.hpp"
#include "dump/dump.hpp"
#include "format.hpp"
#include "interner.hpp"
#include "lexer/lexer.hpp"
#include "lower/lower.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "run.hpp"
#include "source_map.hpp"
#include "verify/verify.hpp"

namespace {

constexpr int exit_ok = 0;
constexpr int exit_failure = 1;
constexpr int exit_usage = 2;

bool verify_failed = false;

int usage() {
    std::cerr << "usage: mosaic <lex|parse> <file.mos>\n       mosaic check [--verify-each] "
                 "<file.mos>...\n"
              << "       mosaic fmt [--check] <file.mos|->...\n"
              << "       mosaic emit-mir [--verify] <file.mos>...\n"
              << "       mosaic run [--trace] <file.mos|directory>...\n";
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

struct MirMode {
    bool emit = false;
    bool verify = false;
    bool ownership = false;
};

void run_mir(
    const mosaic::sema::Resolved& resolved,
    const mosaic::sema::Typed& typed,
    mosaic::base::Interner& interner,
    mosaic::base::Diagnostics& diagnostics,
    const mosaic::base::SourceMap& sources,
    MirMode mode
) {
    const mosaic::mir::Mir mir =
        mosaic::mir::lower_package(resolved, typed, interner, diagnostics, sources);
    if (diagnostics.has_errors()) {
        return;
    }

    const mosaic::mir::Env env{.package = resolved.package, .typed = typed, .interner = interner};
    if (mode.verify) {
        for (const mosaic::mir::Body& body : mir.bodies) {
            for (const auto& error : mosaic::mir::verify(body, env)) {
                std::cerr << "mir verify: " << mosaic::mir::render(error, body, env) << '\n';
                verify_failed = true;
            }
        }
    }

    if (mode.ownership) {
        static_cast<void>(
            mosaic::own::check(mir, env, diagnostics, mosaic::own::Options{.validate = mode.verify})
        );
    }

    if (mode.emit) {
        std::cout << mosaic::mir::dump(mir, env);
    }
}

struct Compilation {
    mosaic::base::SourceMap sources;
    mosaic::base::Diagnostics diagnostics;
    mosaic::base::Interner interner;
    std::vector<mosaic::front::Ast> asts;
    mosaic::sema::Resolved resolved;
    mosaic::sema::Typed typed;
};

std::vector<std::string> expand_paths(const std::vector<std::string>& paths) {
    std::vector<std::string> expanded;

    for (const std::string& path : paths) {
        std::error_code error;
        if (!std::filesystem::is_directory(path, error)) {
            expanded.push_back(path);
            continue;
        }

        std::vector<std::string> found;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(path, error)) {
            if (entry.is_regular_file() && entry.path().extension() == ".mos") {
                found.push_back(entry.path().string());
            }
        }

        std::ranges::sort(found);
        expanded.insert(expanded.end(), found.begin(), found.end());
    }
    return expanded;
}

bool analyze(Compilation& compilation, const std::vector<std::string>& paths) {
    std::vector<mosaic::base::FileId> files;

    for (const std::string& path : paths) {
        const auto added = load_source(path, compilation.sources);
        if (!added) {
            return false;
        }

        files.push_back(*added);
        compilation.asts.push_back(
            mosaic::front::parse(
                *added,
                compilation.sources.file(*added).text(),
                compilation.interner,
                compilation.diagnostics
            )
        );
    }

    if (compilation.diagnostics.has_errors()) {
        return true;
    }

    std::vector<mosaic::sema::Unit> units;
    units.reserve(compilation.asts.size());
    for (std::size_t i = 0; i < compilation.asts.size(); ++i) {
        units.push_back(mosaic::sema::Unit{.file = files[i], .ast = &compilation.asts[i]});
    }

    compilation.resolved = mosaic::sema::resolve_package(
        units,
        compilation.sources,
        compilation.interner,
        compilation.diagnostics
    );
    if (compilation.diagnostics.has_errors()) {
        return true;
    }

    compilation.typed = mosaic::sema::check_package(
        compilation.resolved,
        compilation.interner,
        compilation.diagnostics
    );
    return true;
}

void print_diagnostics(const Compilation& compilation) {
    for (const auto& diagnostic : compilation.diagnostics.all()) {
        std::cerr << mosaic::base::render(diagnostic, compilation.sources);
    }
}

int check_command(const std::vector<std::string>& paths, MirMode mode) {
    Compilation compilation;
    if (!analyze(compilation, paths)) {
        return exit_failure;
    }

    if (!compilation.diagnostics.has_errors()) {
        run_mir(
            compilation.resolved,
            compilation.typed,
            compilation.interner,
            compilation.diagnostics,
            compilation.sources,
            mode
        );
    }

    print_diagnostics(compilation);
    return compilation.diagnostics.has_errors() || verify_failed ? exit_failure : exit_ok;
}

int run_command(const std::vector<std::string>& paths, bool trace) {
    Compilation compilation;
    if (!analyze(compilation, paths)) {
        return exit_failure;
    }

    if (compilation.diagnostics.has_errors()) {
        print_diagnostics(compilation);
        return exit_failure;
    }

    const mosaic::mir::Mir mir = mosaic::mir::lower_package(
        compilation.resolved,
        compilation.typed,
        compilation.interner,
        compilation.diagnostics,
        compilation.sources
    );

    const mosaic::mir::Env env{
        .package = compilation.resolved.package,
        .typed = compilation.typed,
        .interner = compilation.interner,
    };
    if (!compilation.diagnostics.has_errors()) {
        static_cast<void>(
            mosaic::own::check(mir, env, compilation.diagnostics, mosaic::own::Options{})
        );
    }

    print_diagnostics(compilation);
    if (compilation.diagnostics.has_errors()) {
        return exit_failure;
    }

    const mosaic::interp::Options options{.trace = trace};
    const mosaic::interp::Streams streams{.out = std::cout, .err = std::cerr};
    return mosaic::interp::run_main(mir, env, compilation.sources, options, streams).exit_code;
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
        MirMode mode{.ownership = true};
        std::vector<std::string> paths;
        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "--verify-each") {
                mode.verify = true;
            } else {
                paths.emplace_back(argument);
            }
        }
        return paths.empty() ? usage() : check_command(paths, mode);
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
        return paths.empty() ? usage()
                             : check_command(paths, MirMode{.emit = true, .verify = verify_flag});
    }
    if (command == "run") {
        bool trace = false;
        std::vector<std::string> paths;
        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "--trace") {
                trace = true;
            } else {
                paths.emplace_back(argument);
            }
        }

        paths = expand_paths(paths);
        return paths.empty() ? usage() : run_command(paths, trace);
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
