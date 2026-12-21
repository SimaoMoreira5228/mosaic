#include <charconv>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "abi/symbol.hpp"
#include "ast/dump/dump.hpp"
#include "c/backend/c_backend.hpp"
#include "check.hpp"
#include "diagnostics.hpp"
#include "diagnostics/checkfree.hpp"
#include "diagnostics/diagnostics_json.hpp"
#include "diagnostics/trust_report.hpp"
#include "dump/dump.hpp"
#include "format.hpp"
#include "interner.hpp"
#include "lexer/lexer.hpp"
#include "lower/lower.hpp"
#include "parser/parser.hpp"
#include "project/deps/resolve.hpp"
#include "run/pipeline.hpp"
#include "run/source_io.hpp"
#include "run/watch.hpp"
#include "source_map.hpp"
#include "verify/verify.hpp"

#include "commands.hpp"

namespace mosaic::driver {

namespace {

bool verify_failed = false;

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

}

int usage() {
    std::cerr
        << "usage: mosaic --version\n"
        << "       mosaic <lex|parse> <file.mos>\n"
        << "       mosaic fmt [--check] <file.mos|->...\n"
        << "       mosaic explain <CODE>\n"
        << "       mosaic demangle <symbol>\n"
        << "       mosaic emit-mir [--verify] [--target <triple>] [--sysroot <dir>] "
           "[file.mos...]\n"
        << "       mosaic expand <Type> [--target <triple>] [--sysroot <dir>] "
           "[file.mos|directory...]\n"
        << "       mosaic check [--verify-each] [--bce-report] [--trust-report] [--watch] "
           "[--watch-interval-ms <n>] [--jobs <n>] [--format=json|sarif] "
           "[--target <triple>] [--sysroot <dir>] [file.mos...]\n"
        << "       mosaic test [--interp] [--trace] [--list] [--jobs <n>] [--filter <text>] "
           "[--target <triple>] [--sysroot <dir>] [file.mos|directory...]\n"
        << "       mosaic run [--watch] [--watch-interval-ms <n>] [--jobs <n>] [--trace] "
           "[--paranoid] [--debug] [--via-c] "
           "[--cc <compiler>] [--c-profile portable|extensions] [--cflag <flag>] "
           "[--c-units whole|batch|function] [--c-batch-size <n>] "
           "[--target <triple>] [--sysroot <dir>] [file.mos|directory...]\n"
        << "       mosaic emit-c [--library] [--jobs <n>] [--target <triple>] [--sysroot <dir>] "
           "[--c-profile portable|extensions] [--split <dir>] [file.mos|directory...] "
           "[-o out.c]\n"
        << "       mosaic emit-header [--c-profile portable|extensions] [--target <triple>] "
           "[--sysroot <dir>] [file.mos|directory...] [-o out.h]\n"
        << "       mosaic build [file.mos|directory...] [-o <exe>] [--shared] [--cc <compiler>] "
           "[--cflag <flag>] [--c-profile portable|extensions] "
           "[--c-units whole|batch|function] [--c-batch-size <n>] [--debug] [--jobs <n>] "
           "[--target <triple>] [--sysroot <dir>] [--timings]\n"
        << "       mosaic tree\n"
        << "       mosaic vendor\n"
        << "       mosaic c-import compdb [-o compile_commands.json]\n"
        << "       mosaic c-import inspect [--strip-prefix <p>] <name|header>\n"
        << "       mosaic c-analyze [--format=json|human|sarif] [--compdb <db>] [-I<dir>] "
           "[-D<name>[=<value>]] [--std <standard>] [--target <triple>] "
           "<file.c|file.h|compile_commands.json>...\n"
        << "       mosaic audit [--format=json|human] <binary>...\n"
        << "       mosaic doctor [--format=json|human] [--target <triple>]\n"
        << "       mosaic cc [options] <file.c|file.o>...\n"
        << "       mosaic fetch-msvc-sdk [--target <triple>] [--accept-license] "
           "[--manifest <file>] [--cache-dir <dir>]\n"
        << "       mosaic update [dependency]\n"
        << "       mosaic lsp\n"
        << "       mosaic mcp\n"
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

int check_command(
    const std::vector<std::string>& paths,
    MirMode mode,
    mosaic::driver::DiagnosticFormat format,
    std::string_view target,
    std::string_view sysroot,
    int jobs
);

int check_watch_command(
    const std::vector<std::string>& initial_paths,
    MirMode mode,
    mosaic::driver::DiagnosticFormat format,
    std::string_view target,
    std::string_view sysroot,
    int interval_ms,
    int jobs
) {
    std::vector<std::string> paths = initial_paths;
    std::cerr << "watching " << paths.size() << " file(s)\n";

    const std::chrono::milliseconds interval(interval_ms);
    while (true) {
        const int result = check_command(paths, mode, format, target, sysroot, jobs);
        std::cerr << (result == exit_ok ? "check ok\n" : "check failed\n");
        std::cerr.flush();

        std::vector<mosaic::driver::FileStamp> stamps = mosaic::driver::stamps_of(paths);
        while (!mosaic::driver::any_file_changed(paths, stamps)) {
            std::this_thread::sleep_for(interval);
        }
        paths = mosaic::driver::expand_paths(initial_paths);
    }
}

namespace {

int check_report_into(
    const std::vector<std::string>& paths,
    MirMode mode,
    std::string_view target,
    std::string_view sysroot,
    int jobs,
    Compilation& compilation
) {
    compilation.target = std::string(target);
    compilation.sysroot = std::string(sysroot);
    compilation.contract_paths = mode.contracts;
    compilation.jobs = jobs;
    if (!mosaic::driver::analyze(compilation, paths)) {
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

    return compilation.diagnostics.has_errors() || verify_failed ? exit_failure : exit_ok;
}

}

int check_command(
    const std::vector<std::string>& paths,
    MirMode mode,
    mosaic::driver::DiagnosticFormat format,
    std::string_view target,
    std::string_view sysroot,
    int jobs
) {
    Compilation compilation;
    const int status = check_report_into(paths, mode, target, sysroot, jobs, compilation);

    if (mode.trust_report && !compilation.resolved.package.units.empty()) {
        report_trust(compilation, std::cout);
    }

    mosaic::driver::print_diagnostics(compilation, format);
    return status;
}

int expand_command(
    const std::string& type_name,
    const std::vector<std::string>& paths,
    std::string_view target,
    std::string_view sysroot
) {
    Compilation compilation;
    compilation.target = std::string(target);
    compilation.sysroot = std::string(sysroot);
    compilation.force_meta_expansion = true;
    if (!mosaic::driver::analyze(compilation, paths)) {
        return exit_failure;
    }

    if (!compilation.diagnostics.has_errors()) {
        run_mir(
            compilation.resolved,
            compilation.typed,
            compilation.interner,
            compilation.diagnostics,
            compilation.sources,
            MirMode{.ownership = true}
        );
    }

    mosaic::driver::print_diagnostics(compilation);
    if (compilation.diagnostics.has_errors()) {
        return exit_failure;
    }

    std::vector<const ExpandedDeclaration*> matches;
    for (const ExpandedDeclaration& declaration : compilation.expansions) {
        const std::size_t dot = declaration.target.rfind('.');
        const std::string_view short_name = dot == std::string::npos
            ? std::string_view(declaration.target)
            : std::string_view(declaration.target).substr(dot + 1);
        if (declaration.target == type_name || short_name == type_name) {
            matches.push_back(&declaration);
        }
    }
    if (matches.empty()) {
        std::cerr << "error: no generated declarations for `" << type_name << "`\n";
        return exit_failure;
    }

    for (std::size_t index = 0; index < matches.size(); ++index) {
        const ExpandedDeclaration& declaration = *matches[index];
        std::cout << "// target: " << declaration.target << '\n';
        std::cout << "// generator: " << declaration.generator;
        if (!declaration.generator_path.empty()) {
            std::cout << " at " << declaration.generator_path;
            if (declaration.generator_line != 0) {
                std::cout << ':' << declaration.generator_line << ':'
                          << declaration.generator_column;
            }
        }
        std::cout << '\n';
        if (!declaration.application_path.empty()) {
            std::cout << "// applied at " << declaration.application_path;
            if (declaration.application_line != 0) {
                std::cout << ':' << declaration.application_line << ':'
                          << declaration.application_column;
            }
            std::cout << '\n';
        }
        std::cout << declaration.text;
        if (declaration.text.empty() || declaration.text.back() != '\n') {
            std::cout << '\n';
        }
        if (index + 1 < matches.size()) {
            std::cout << '\n';
        }
    }
    return exit_ok;
}

CheckReport check_report(
    const std::vector<std::string>& paths,
    MirMode mode,
    std::string_view target,
    std::string_view sysroot,
    int jobs
) {
    Compilation compilation;
    const int status = check_report_into(paths, mode, target, sysroot, jobs, compilation);
    return CheckReport{
        .status = status,
        .json = diagnostics_json(compilation.diagnostics, compilation.sources),
    };
}

int run_command(
    const std::vector<std::string>& paths,
    bool trace,
    bool paranoid,
    std::string_view target,
    std::string_view sysroot,
    int jobs
) {
    Compilation compilation;
    compilation.target = std::string(target);
    compilation.sysroot = std::string(sysroot);
    compilation.jobs = jobs;
    if (!mosaic::driver::analyze(compilation, paths)) {
        return exit_failure;
    }

    return mosaic::driver::run_program(compilation, trace, paranoid);
}

int demangle_command(std::string_view symbol) {
    const std::optional<mosaic::cgen::DemangledSymbol> demangled =
        mosaic::cgen::demangle_symbol(symbol);
    if (!demangled) {
        std::cerr << "error: '" << symbol << "' is not a valid Mosaic symbol\n";
        return exit_failure;
    }

    std::cout << demangled->module << "::" << demangled->name;
    if (demangled->signature_hash) {
        std::cout << " [sig=" << *demangled->signature_hash;
        if (demangled->substitution_hash) {
            std::cout << " subst=" << *demangled->substitution_hash;
        }
        std::cout << ']';
    }
    std::cout << '\n';
    return exit_ok;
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
        } else if (argument == "--debug") {
            parsed.debug = true;
        } else if (argument == "--library") {
            parsed.library = true;
        } else if (argument == "--shared") {
            parsed.shared = true;
        } else if (argument == "-o" && has_value) {
            parsed.output = argv[++i];
        } else if (argument == "--cc" && has_value) {
            parsed.compiler = argv[++i];
        } else if (argument == "--c-profile" && has_value) {
            const std::string_view profile = argv[++i];
            if (profile == "portable") {
                parsed.profile = mosaic::cgen::CProfile::Portable;
            } else if (profile == "extensions") {
                parsed.profile = mosaic::cgen::CProfile::Extensions;
            } else {
                parsed.valid = false;
            }
        } else if (argument == "--target" && has_value) {
            parsed.target = argv[++i];
        } else if (argument.starts_with("--target=")) {
            parsed.target = std::string(argument.substr(9));
        } else if (argument == "--sysroot" && has_value) {
            parsed.sysroot = argv[++i];
        } else if (argument.starts_with("--sysroot=")) {
            parsed.sysroot = std::string(argument.substr(10));
        } else if (argument == "--jobs" || argument.starts_with("--jobs=")) {
            std::string_view value;
            if (argument == "--jobs") {
                if (!has_value) {
                    parsed.valid = false;
                    continue;
                }
                value = argv[++i];
            } else {
                value = argument.substr(7);
            }
            int jobs = 0;
            const auto parsed_value =
                std::from_chars(value.data(), value.data() + value.size(), jobs);
            if (parsed_value.ec != std::errc{} || parsed_value.ptr != value.data() + value.size() ||
                jobs < 1) {
                parsed.valid = false;
            } else {
                parsed.jobs = jobs;
            }
        } else if (argument == "--c-units" || argument.starts_with("--c-units=")) {
            std::string_view value;
            if (argument == "--c-units") {
                if (!has_value) {
                    parsed.valid = false;
                    continue;
                }
                value = argv[++i];
            } else {
                value = argument.substr(10);
            }
            if (value == "function") {
                parsed.c_units = mosaic::driver::CUnitMode::Function;
            } else if (value == "batch") {
                parsed.c_units = mosaic::driver::CUnitMode::Batch;
            } else if (value == "whole") {
                parsed.c_units = mosaic::driver::CUnitMode::Whole;
            } else {
                parsed.valid = false;
                continue;
            }
            parsed.c_units_set = true;
        } else if (argument == "--c-batch-size" || argument.starts_with("--c-batch-size=")) {
            std::string_view value;
            if (argument == "--c-batch-size") {
                if (!has_value) {
                    parsed.valid = false;
                    continue;
                }
                value = argv[++i];
            } else {
                value = argument.substr(15);
            }
            int batch = 0;
            const auto parsed_value =
                std::from_chars(value.data(), value.data() + value.size(), batch);
            if (parsed_value.ec != std::errc{} || parsed_value.ptr != value.data() + value.size() ||
                batch < 1) {
                parsed.valid = false;
            } else {
                parsed.c_batch_size = batch;
            }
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
