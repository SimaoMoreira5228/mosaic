#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "ast/dump.hpp"
#include "c_imports.hpp"
#include "check.hpp"
#include "check/check.hpp"
#include "diagnostics.hpp"
#include "dump/dump.hpp"
#include "emit.hpp"
#include "format.hpp"
#include "interner.hpp"
#include "lexer/lexer.hpp"
#include "lower/lower.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "project/resolve.hpp"
#include "project/tree.hpp"
#include "project/vendor.hpp"
#include "run.hpp"
#include "source_io.hpp"
#include "source_map.hpp"
#include "std_imports.hpp"
#include "toolchain.hpp"
#include "verify/verify.hpp"

namespace {

using mosaic::driver::load_source;
using mosaic::driver::read_file;

constexpr int exit_ok = 0;
constexpr int exit_failure = 1;
constexpr int exit_usage = 2;

bool verify_failed = false;

int usage() {
    std::cerr << "usage: mosaic <lex|parse> <file.mos>\n       mosaic check [--verify-each] "
                 "[file.mos...]\n"
              << "       mosaic fmt [--check] <file.mos|->...\n"
              << "       mosaic emit-mir [--verify] [file.mos...]\n"
              << "       mosaic run [--trace] [--via-c] [--cc <compiler>] [--cflag <flag>] "
                 "[file.mos|directory...]\n"
              << "       mosaic emit-c [file.mos|directory...] [-o out.c]\n"
              << "       mosaic build [file.mos|directory...] [-o <exe>] [--cc <compiler>] "
                 "[--cflag <flag>]\n"
              << "       mosaic tree\n"
              << "       mosaic vendor\n"
              << "       mosaic update [dependency]\n"
              << "       (with no paths, the nearest mosaic.toml is used)\n";
    return exit_usage;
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
    mosaic::driver::SourceSet set;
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

std::optional<mosaic::driver::Project> current_project() {
    std::string error;
    std::optional<mosaic::driver::Project> project = mosaic::driver::current_project(error);
    if (!project) {
        std::cerr << "error: " << error << '\n';
    }
    return project;
}

bool analyze(Compilation& compilation, const std::vector<std::string>& paths) {
    for (const std::string& path : paths) {
        const auto added = load_source(path, compilation.sources);
        if (!added) {
            return false;
        }

        compilation.set.files.push_back(*added);
        compilation.set.asts.push_back(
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

    mosaic::driver::load_std_imports(
        compilation.set,
        compilation.sources,
        compilation.interner,
        compilation.diagnostics
    );
    if (compilation.diagnostics.has_errors()) {
        return true;
    }

    mosaic::driver::load_c_imports(
        compilation.set,
        compilation.sources,
        compilation.interner,
        compilation.diagnostics
    );
    if (compilation.diagnostics.has_errors()) {
        return true;
    }

    std::vector<mosaic::sema::Unit> units;
    units.reserve(compilation.set.asts.size());
    for (std::size_t i = 0; i < compilation.set.asts.size(); ++i) {
        units.push_back(
            mosaic::sema::Unit{.file = compilation.set.files[i], .ast = &compilation.set.asts[i]}
        );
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

bool write_file(const std::string& path, const std::string& contents);

struct CArguments {
    std::string output;
    std::string compiler;
    std::vector<std::string> flags;
    std::vector<std::string> paths;
    bool via_c = false;
    bool valid = true;
};

CArguments parse_c_arguments(int argc, char** argv) {
    CArguments parsed;

    for (int i = 2; i < argc; ++i) {
        const std::string_view argument = argv[i];
        const bool has_value = i + 1 < argc;

        if (argument == "--via-c") {
            parsed.via_c = true;
        } else if (argument == "-o" && has_value) {
            parsed.output = argv[++i];
        } else if (argument == "--cc" && has_value) {
            parsed.compiler = argv[++i];
        } else if (argument == "--cflag" && has_value) {
            parsed.flags.emplace_back(argv[++i]);
        } else if (argument.starts_with("-")) {
            parsed.valid = false;
        } else {
            parsed.paths.emplace_back(argument);
        }
    }

    parsed.paths = expand_paths(parsed.paths);
    return parsed;
}

std::optional<std::string> generate_c(const std::vector<std::string>& paths) {
    Compilation compilation;
    if (!analyze(compilation, paths)) {
        return std::nullopt;
    }

    mosaic::mir::Mir mir;
    const mosaic::mir::Env env{
        .package = compilation.resolved.package,
        .typed = compilation.typed,
        .interner = compilation.interner,
    };

    if (!compilation.diagnostics.has_errors()) {
        mir = mosaic::mir::lower_package(
            compilation.resolved,
            compilation.typed,
            compilation.interner,
            compilation.diagnostics,
            compilation.sources
        );
    }

    if (!compilation.diagnostics.has_errors()) {
        static_cast<void>(
            mosaic::own::check(mir, env, compilation.diagnostics, mosaic::own::Options{})
        );
    }

    print_diagnostics(compilation);
    if (compilation.diagnostics.has_errors()) {
        return std::nullopt;
    }

    std::string text;
    const mosaic::cgen::Options options{.includes = compilation.set.includes};
    const auto emitted = mosaic::cgen::emit_c(mir, env, compilation.sources, options, text);
    if (!emitted) {
        std::cerr << "error[" << emitted.error().code << "]: " << emitted.error().message << '\n';
        return std::nullopt;
    }
    return text;
}

int emit_c_command(const CArguments& arguments) {
    if (arguments.paths.empty() || !arguments.valid) {
        return usage();
    }

    const auto text = generate_c(arguments.paths);
    if (!text) {
        return exit_failure;
    }

    if (arguments.output.empty()) {
        std::cout << *text;
        return exit_ok;
    }

    if (!write_file(arguments.output, *text)) {
        std::cerr << "error: cannot write " << arguments.output << '\n';
        return exit_failure;
    }
    return exit_ok;
}

int build_command(const CArguments& arguments) {
    const bool needs_output = !arguments.via_c && arguments.output.empty();
    if (arguments.paths.empty() || !arguments.valid || needs_output) {
        return usage();
    }

    const auto compiler = mosaic::driver::find_c_compiler(arguments.compiler);
    if (!compiler) {
        std::cerr << "error: no C compiler found (set $CC or install cc, clang or gcc)\n";
        return exit_failure;
    }

    const auto text = generate_c(arguments.paths);
    if (!text) {
        return exit_failure;
    }

    std::random_device entropy;
    std::error_code error;
    const std::filesystem::path scratch = std::filesystem::temp_directory_path(error) /
        ("mosaic-" + std::to_string(entropy()) + std::to_string(entropy()));
    std::filesystem::create_directories(scratch, error);
    if (error) {
        std::cerr << "error: cannot create a temporary directory\n";
        return exit_failure;
    }

    const std::string source = (scratch / "program.c").string();
    const std::string executable =
        arguments.via_c ? (scratch / "program").string() : arguments.output;

    int result = exit_failure;
    if (!write_file(source, *text)) {
        std::cerr << "error: cannot write " << source << '\n';
    } else {
        const auto command =
            mosaic::driver::compile_command(*compiler, source, executable, arguments.flags);
        result = mosaic::driver::run_process(command);
        if (result != 0) {
            std::cerr << "error: the C compiler failed\n";
            result = exit_failure;
        } else if (arguments.via_c) {
            result = mosaic::driver::run_process({executable});
        }
    }

    std::filesystem::remove_all(scratch, error);
    return result;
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
    if (argc < 2) {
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

        if (paths.empty()) {
            const std::optional<mosaic::driver::Project> project = current_project();
            if (!project) {
                return exit_failure;
            }
            paths = project->sources;
        }
        return check_command(paths, mode);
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

        if (paths.empty()) {
            const std::optional<mosaic::driver::Project> project = current_project();
            if (!project) {
                return exit_failure;
            }
            paths = project->sources;
        }
        return check_command(paths, MirMode{.emit = true, .verify = verify_flag});
    }
    if (command == "vendor") {
        std::string error;
        if (!mosaic::driver::vendor_project(std::filesystem::current_path(), error)) {
            std::cerr << "error: " << error << '\n';
            return exit_failure;
        }
        return exit_ok;
    }
    if (command == "tree") {
        std::string error;
        if (!mosaic::driver::print_tree(std::filesystem::current_path(), std::cout, error)) {
            std::cerr << "error: " << error << '\n';
            return exit_failure;
        }
        return exit_ok;
    }
    if (command == "update") {
        std::string name;
        if (argc > 2) {
            name = argv[2];
        }

        const std::optional<std::filesystem::path> manifest =
            mosaic::driver::find_project_manifest(std::filesystem::current_path());
        if (!manifest) {
            std::cerr << "error: no mosaic.toml found\n";
            return exit_failure;
        }

        std::string error;
        if (!mosaic::driver::forget_lock_entry(*manifest, name, error)) {
            std::cerr << "error: " << error << '\n';
            return exit_failure;
        }
        return exit_ok;
    }
    if (command == "emit-c") {
        CArguments arguments = parse_c_arguments(argc, argv);
        if (arguments.paths.empty()) {
            const std::optional<mosaic::driver::Project> project = current_project();
            if (!project) {
                return exit_failure;
            }
            arguments.paths = project->sources;
        }
        return emit_c_command(arguments);
    }
    if (command == "build") {
        CArguments arguments = parse_c_arguments(argc, argv);
        std::optional<mosaic::driver::Project> project;

        if (arguments.paths.empty()) {
            project = current_project();
            if (!project) {
                return exit_failure;
            }
            arguments.paths = project->sources;
        }

        if (arguments.output.empty() && !arguments.via_c) {
            if (!project) {
                std::cerr << "error: build needs -o outside a project\n";
                return exit_failure;
            }

            const std::filesystem::path output = project->root / "build" / project->name;
            std::error_code error;
            std::filesystem::create_directories(output.parent_path(), error);
            if (error) {
                std::cerr << "error: cannot create " << output.parent_path().string() << '\n';
                return exit_failure;
            }
            arguments.output = output.string();
        }

        return build_command(arguments);
    }
    if (command == "run" && std::string_view(argc > 2 ? argv[2] : "") == "--via-c") {
        CArguments arguments = parse_c_arguments(argc, argv);
        arguments.via_c = true;
        if (arguments.paths.empty()) {
            const std::optional<mosaic::driver::Project> project = current_project();
            if (!project) {
                return exit_failure;
            }
            arguments.paths = project->sources;
        }
        return build_command(arguments);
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

        if (paths.empty()) {
            const std::optional<mosaic::driver::Project> project = current_project();
            if (!project) {
                return exit_failure;
            }
            paths = project->sources;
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
