#include <charconv>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "ast/dump.hpp"
#include "c_backend.hpp"
#include "c_compdb.hpp"
#include "c_import_inspect.hpp"
#include "check.hpp"
#include "check/check.hpp"
#include "checkfree.hpp"
#include "diagnostics.hpp"
#include "dump/dump.hpp"
#include "explain.hpp"
#include "format.hpp"
#include "interner.hpp"
#include "lexer/lexer.hpp"
#include "lower/lower.hpp"
#include "lsp/server.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "pipeline.hpp"
#include "project/resolve.hpp"
#include "project/tree.hpp"
#include "project/vendor.hpp"
#include "source_io.hpp"
#include "source_map.hpp"
#include "std_imports.hpp"
#include "test_runner.hpp"
#include "verify/verify.hpp"
#include "watch.hpp"

namespace {

using mosaic::driver::Compilation;
using mosaic::driver::exit_failure;
using mosaic::driver::exit_ok;
using mosaic::driver::exit_usage;

bool verify_failed = false;

int usage() {
    std::cerr
        << "usage: mosaic <lex|parse> <file.mos>\n"
        << "       mosaic fmt [--check] <file.mos|->...\n"
        << "       mosaic explain <CODE>\n"
        << "       mosaic emit-mir [--verify] [--target <triple>] [--sysroot <dir>] "
           "[file.mos...]\n"
        << "       mosaic check [--verify-each] [--bce-report] [--watch] "
           "[--watch-interval-ms <n>] [--format=json|sarif] [--target <triple>] "
           "[--sysroot <dir>] [file.mos...]\n"
        << "       mosaic test [--interp] [--trace] [--list] [--jobs <n>] [--filter <text>] "
           "[--target <triple>] [--sysroot <dir>] [file.mos|directory...]\n"
        << "       mosaic run [--watch] [--watch-interval-ms <n>] [--trace] [--via-c] "
           "[--cc <compiler>] [--cflag <flag>] "
           "[--target <triple>] [--sysroot <dir>] [file.mos|directory...]\n"
        << "       mosaic emit-c [--library] [--target <triple>] [--sysroot <dir>] "
           "[--split <dir>] [file.mos|directory...] [-o out.c]\n"
        << "       mosaic emit-header [--target <triple>] [--sysroot <dir>] "
           "[file.mos|directory...] [-o out.h]\n"
        << "       mosaic build [file.mos|directory...] [-o <exe>] [--shared] [--cc <compiler>] "
           "[--cflag <flag>] [--target <triple>] [--sysroot <dir>] [--timings]\n"
        << "       mosaic tree\n"
        << "       mosaic vendor\n"
        << "       mosaic c-import compdb [-o compile_commands.json]\n"
        << "       mosaic c-import inspect [--strip-prefix <p>] <name|header>\n"
        << "       mosaic update [dependency]\n"
        << "       mosaic lsp\n"
        << "       (with no paths, the nearest mosaic.toml is used)\n";
    return exit_usage;
}

int lex_command(const std::string& path) {
    mosaic::base::SourceMap sources;
    const auto added = mosaic::driver::load_source(path, sources);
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
    const auto added = mosaic::driver::load_source(path, sources);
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
    bool bce_report = false;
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

    if (mode.bce_report) {
        mosaic::driver::report_remaining_checks(mir, env, sources);
    }
    mosaic::driver::enforce_checkfree(mir, env, diagnostics);

    if (mode.ownership) {
        static_cast<void>(
            mosaic::own::check(mir, env, diagnostics, mosaic::own::Options{.validate = mode.verify})
        );
    }

    if (mode.emit) {
        std::cout << mosaic::mir::dump(mir, env);
    }
}

int check_command(
    const std::vector<std::string>& paths,
    MirMode mode,
    mosaic::driver::DiagnosticFormat format,
    std::string_view target,
    std::string_view sysroot
);

int check_watch_command(
    const std::vector<std::string>& initial_paths,
    MirMode mode,
    mosaic::driver::DiagnosticFormat format,
    std::string_view target,
    std::string_view sysroot,
    int interval_ms
) {
    std::vector<std::string> paths = initial_paths;
    std::cerr << "watching " << paths.size() << " file(s)\n";

    const std::chrono::milliseconds interval(interval_ms);
    while (true) {
        const int result = check_command(paths, mode, format, target, sysroot);
        std::cerr << (result == exit_ok ? "check ok\n" : "check failed\n");
        std::cerr.flush();

        std::vector<mosaic::driver::FileStamp> stamps = mosaic::driver::stamps_of(paths);
        while (!mosaic::driver::any_file_changed(paths, stamps)) {
            std::this_thread::sleep_for(interval);
        }
        paths = mosaic::driver::expand_paths(initial_paths);
    }
}

int check_command(
    const std::vector<std::string>& paths,
    MirMode mode,
    mosaic::driver::DiagnosticFormat format,
    std::string_view target,
    std::string_view sysroot
) {
    Compilation compilation;
    compilation.target = std::string(target);
    compilation.sysroot = std::string(sysroot);
    if (!mosaic::driver::analyze(compilation, paths)) {
        mosaic::driver::print_diagnostics(compilation, format);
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

    mosaic::driver::print_diagnostics(compilation, format);
    return compilation.diagnostics.has_errors() || verify_failed ? exit_failure : exit_ok;
}

int run_command(
    const std::vector<std::string>& paths,
    bool trace,
    std::string_view target,
    std::string_view sysroot
) {
    Compilation compilation;
    compilation.target = std::string(target);
    compilation.sysroot = std::string(sysroot);
    if (!mosaic::driver::analyze(compilation, paths)) {
        return exit_failure;
    }

    return mosaic::driver::run_program(compilation, trace);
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
    } else if (!mosaic::driver::read_file(path, contents)) {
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

    if (!mosaic::driver::write_file(path, *formatted)) {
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

mosaic::driver::CArguments parse_c_arguments(int argc, char** argv) {
    mosaic::driver::CArguments parsed;

    for (int i = 2; i < argc; ++i) {
        const std::string_view argument = argv[i];
        const bool has_value = i + 1 < argc;

        if (argument == "--via-c") {
            parsed.via_c = true;
        } else if (argument == "--timings") {
            parsed.timings = true;
        } else if (argument == "--library") {
            parsed.library = true;
        } else if (argument == "--shared") {
            parsed.shared = true;
        } else if (argument == "-o" && has_value) {
            parsed.output = argv[++i];
        } else if (argument == "--cc" && has_value) {
            parsed.compiler = argv[++i];
        } else if (argument == "--target" && has_value) {
            parsed.target = argv[++i];
        } else if (argument.starts_with("--target=")) {
            parsed.target = std::string(argument.substr(9));
        } else if (argument == "--sysroot" && has_value) {
            parsed.sysroot = argv[++i];
        } else if (argument.starts_with("--sysroot=")) {
            parsed.sysroot = std::string(argument.substr(10));
        } else if (argument == "--split" && has_value) {
            parsed.split = argv[++i];
        } else if (argument.starts_with("--split=")) {
            parsed.split = std::string(argument.substr(8));
        } else if (argument == "--cflag" && has_value) {
            parsed.flags.emplace_back(argv[++i]);
        } else if (argument.starts_with("-")) {
            parsed.valid = false;
        } else {
            parsed.paths.emplace_back(argument);
        }
    }

    parsed.paths = mosaic::driver::expand_paths(parsed.paths);
    return parsed;
}

std::vector<std::string> project_paths() {
    const std::optional<mosaic::driver::Project> project =
        mosaic::driver::current_project_or_report();
    if (!project) {
        return {};
    }
    return project->sources;
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        return usage();
    }

    const std::string_view command = argv[1];
    if (command == "lsp") {
        if (argc != 2) {
            return usage();
        }
        return mosaic::lsp::run_stdio();
    }
    if (command == "check") {
        MirMode mode{.ownership = true};
        mosaic::driver::DiagnosticFormat format = mosaic::driver::DiagnosticFormat::Human;
        bool watch = false;
        int watch_interval_ms = 200;
        std::string target;
        std::string sysroot;
        std::vector<std::string> paths;
        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "--verify-each") {
                mode.verify = true;
            } else if (argument == "--bce-report") {
                mode.bce_report = true;
            } else if (argument == "--watch") {
                watch = true;
            } else if (argument == "--watch-interval-ms" && i + 1 < argc) {
                try {
                    watch_interval_ms = std::stoi(argv[++i]);
                } catch (...) {
                    std::cerr << "error: --watch-interval-ms needs a positive integer\n";
                    return exit_usage;
                }
                if (watch_interval_ms <= 0) {
                    std::cerr << "error: --watch-interval-ms needs a positive integer\n";
                    return exit_usage;
                }
            } else if (argument.starts_with("--watch-interval-ms=")) {
                try {
                    watch_interval_ms = std::stoi(std::string(argument.substr(20)));
                } catch (...) {
                    std::cerr << "error: --watch-interval-ms needs a positive integer\n";
                    return exit_usage;
                }
                if (watch_interval_ms <= 0) {
                    std::cerr << "error: --watch-interval-ms needs a positive integer\n";
                    return exit_usage;
                }
            } else if (argument == "--target" && i + 1 < argc) {
                target = argv[++i];
            } else if (argument.starts_with("--target=")) {
                target = std::string(argument.substr(9));
            } else if (argument == "--sysroot" && i + 1 < argc) {
                sysroot = argv[++i];
            } else if (argument.starts_with("--sysroot=")) {
                sysroot = std::string(argument.substr(10));
            } else if (argument == "--format=json") {
                format = mosaic::driver::DiagnosticFormat::Json;
            } else if (argument == "--format=sarif") {
                format = mosaic::driver::DiagnosticFormat::Sarif;
            } else if (argument == "--format=human") {
                format = mosaic::driver::DiagnosticFormat::Human;
            } else if (argument.starts_with("--format=")) {
                std::cerr << "error: unsupported --format '" << argument.substr(9)
                          << "'; supported formats: human, json, sarif\n";
                return exit_usage;
            } else {
                paths.emplace_back(argument);
            }
        }

        if (paths.empty()) {
            paths = project_paths();
            if (paths.empty()) {
                return exit_failure;
            }
        }
        if (watch) {
            return check_watch_command(paths, mode, format, target, sysroot, watch_interval_ms);
        }
        return check_command(paths, mode, format, target, sysroot);
    }
    if (command == "emit-mir") {
        bool verify_flag = false;
        std::string target;
        std::string sysroot;
        std::vector<std::string> paths;
        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "--verify") {
                verify_flag = true;
            } else if (argument == "--target" && i + 1 < argc) {
                target = argv[++i];
            } else if (argument.starts_with("--target=")) {
                target = std::string(argument.substr(9));
            } else if (argument == "--sysroot" && i + 1 < argc) {
                sysroot = argv[++i];
            } else if (argument.starts_with("--sysroot=")) {
                sysroot = std::string(argument.substr(10));
            } else {
                paths.emplace_back(argument);
            }
        }

        if (paths.empty()) {
            paths = project_paths();
            if (paths.empty()) {
                return exit_failure;
            }
        }
        return check_command(
            paths,
            MirMode{.emit = true, .verify = verify_flag},
            mosaic::driver::DiagnosticFormat::Human,
            target,
            sysroot
        );
    }
    if (command == "c-import") {
        if (argc >= 3 && std::string_view(argv[2]) == "compdb") {
            return mosaic::driver::compdb_command(std::vector<std::string>(argv + 3, argv + argc));
        }
        if (argc >= 3 && std::string_view(argv[2]) == "inspect") {
            return mosaic::driver::inspect_c_import_command(
                std::vector<std::string>(argv + 3, argv + argc)
            );
        }
        return usage();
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
        mosaic::driver::CArguments arguments = parse_c_arguments(argc, argv);
        if (arguments.paths.empty()) {
            arguments.paths = project_paths();
            if (arguments.paths.empty()) {
                return exit_failure;
            }
        }
        return mosaic::driver::emit_c_command(arguments);
    }
    if (command == "emit-header") {
        mosaic::driver::CArguments arguments = parse_c_arguments(argc, argv);
        if (arguments.paths.empty()) {
            arguments.paths = project_paths();
            if (arguments.paths.empty()) {
                return exit_failure;
            }
        }
        return mosaic::driver::emit_header_command(arguments);
    }
    if (command == "build") {
        mosaic::driver::CArguments arguments = parse_c_arguments(argc, argv);
        std::optional<mosaic::driver::Project> project;

        if (arguments.paths.empty()) {
            project = mosaic::driver::current_project_or_report();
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

        return mosaic::driver::build_command(arguments);
    }
    if (command == "test") {
        bool trace = false;
        bool interp = false;
        bool list = false;
        int jobs = 1;
        std::string filter;
        std::string target;
        std::string sysroot;
        std::vector<std::string> paths;

        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "--trace") {
                trace = true;
            } else if (argument == "--interp") {
                interp = true;
            } else if (argument == "--list") {
                list = true;
            } else if (argument == "--jobs" || argument.starts_with("--jobs=")) {
                std::string_view value;
                if (argument == "--jobs") {
                    if (i + 1 >= argc) {
                        std::cerr << "error: --jobs expects a positive integer\n";
                        return exit_usage;
                    }
                    value = argv[++i];
                } else {
                    value = argument.substr(7);
                }

                const auto parsed =
                    std::from_chars(value.data(), value.data() + value.size(), jobs);
                if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
                    jobs <= 0) {
                    std::cerr << "error: --jobs expects a positive integer\n";
                    return exit_usage;
                }
            } else if (argument == "--filter" && i + 1 < argc) {
                filter = argv[++i];
            } else if (argument.starts_with("--filter=")) {
                filter = std::string(argument.substr(9));
            } else if (argument == "--target" && i + 1 < argc) {
                target = argv[++i];
            } else if (argument.starts_with("--target=")) {
                target = std::string(argument.substr(9));
            } else if (argument == "--sysroot" && i + 1 < argc) {
                sysroot = argv[++i];
            } else if (argument.starts_with("--sysroot=")) {
                sysroot = std::string(argument.substr(10));
            } else {
                paths.emplace_back(argument);
            }
        }

        if (paths.empty()) {
            paths = project_paths();
            if (paths.empty()) {
                return exit_failure;
            }
        }

        return mosaic::driver::test_command(
            paths,
            trace,
            target,
            sysroot,
            interp,
            list,
            jobs,
            filter
        );
    }
    if (command == "run" && std::string_view(argc > 2 ? argv[2] : "") == "--via-c") {
        for (int i = 3; i < argc; ++i) {
            if (std::string_view(argv[i]) == "--watch") {
                std::cerr << "error: --watch cannot be combined with --via-c; hot watch always "
                             "builds a shared object\n";
                return exit_usage;
            }
        }
        mosaic::driver::CArguments arguments = parse_c_arguments(argc, argv);
        arguments.via_c = true;
        if (arguments.paths.empty()) {
            arguments.paths = project_paths();
            if (arguments.paths.empty()) {
                return exit_failure;
            }
        }
        return mosaic::driver::build_command(arguments);
    }
    if (command == "run") {
        bool trace = false;
        bool watch = false;
        int watch_interval_ms = 200;
        std::string target;
        std::string sysroot;
        std::vector<std::string> paths;
        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "--trace") {
                trace = true;
            } else if (argument == "--via-c") {
                if (watch) {
                    std::cerr << "error: --watch cannot be combined with --via-c; hot watch always "
                                 "builds a shared object\n";
                    return exit_usage;
                }
                std::cerr << "error: --via-c must be the first argument after run\n";
                return exit_usage;
            } else if (argument == "--watch") {
                watch = true;
            } else if (
                argument == "--watch-interval-ms" || argument.starts_with("--watch-interval-ms=")
            ) {
                std::string_view value;
                if (argument == "--watch-interval-ms") {
                    if (i + 1 >= argc) {
                        std::cerr << "error: --watch-interval-ms needs a value\n";
                        return exit_usage;
                    }
                    value = argv[++i];
                } else {
                    value = argument.substr(20);
                }

                const auto parsed =
                    std::from_chars(value.data(), value.data() + value.size(), watch_interval_ms);
                if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
                    watch_interval_ms <= 0) {
                    std::cerr << "error: --watch-interval-ms expects a positive integer\n";
                    return exit_usage;
                }
            } else if (argument == "--target" && i + 1 < argc) {
                target = argv[++i];
            } else if (argument.starts_with("--target=")) {
                target = std::string(argument.substr(9));
            } else if (argument == "--sysroot" && i + 1 < argc) {
                sysroot = argv[++i];
            } else if (argument.starts_with("--sysroot=")) {
                sysroot = std::string(argument.substr(10));
            } else {
                paths.emplace_back(argument);
            }
        }

        if (paths.empty()) {
            paths = project_paths();
            if (paths.empty()) {
                return exit_failure;
            }
        }

        paths = mosaic::driver::expand_paths(paths);
        if (paths.empty()) {
            return usage();
        }
        if (watch) {
            return mosaic::driver::watch_command(
                paths,
                mosaic::driver::WatchOptions{
                    .interval_ms = watch_interval_ms,
                    .trace = trace,
                    .target = target,
                    .sysroot = sysroot,
                }
            );
        }
        return run_command(paths, trace, target, sysroot);
    }
    if (command == "fmt") {
        return fmt_command(std::vector<std::string>(argv + 2, argv + argc));
    }
    if (command == "explain") {
        if (argc != 3) {
            return usage();
        }
        return mosaic::driver::explain_command(argv[2]);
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
