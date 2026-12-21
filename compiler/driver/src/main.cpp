#include <charconv>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "audit/audit_command.hpp"
#include "c/analyze/c_analyze.hpp"
#include "c/backend/c_backend.hpp"
#include "c/contract/c_contract_command.hpp"
#include "c/import/c_compdb.hpp"
#include "c/import/c_import_inspect.hpp"
#include "cc/cc_command.hpp"
#include "commands.hpp"
#include "diagnostics/explain.hpp"
#include "doctor/doctor_command.hpp"
#include "lsp/server.hpp"
#include "mcp/server.hpp"
#include "msvc/msvc_command.hpp"
#include "project/deps/resolve.hpp"
#include "project/deps/tree.hpp"
#include "project/deps/vendor.hpp"
#include "run/pipeline.hpp"
#include "run/test_runner.hpp"
#include "run/watch.hpp"
#include "toolchain.hpp"

namespace {

using mosaic::driver::Compilation;
using mosaic::driver::exit_failure;
using mosaic::driver::exit_ok;
using mosaic::driver::exit_usage;

using mosaic::driver::check_command;
using mosaic::driver::check_watch_command;
using mosaic::driver::fmt_command;
using mosaic::driver::lex_command;
using mosaic::driver::MirMode;
using mosaic::driver::parse_c_arguments;
using mosaic::driver::parse_command;
using mosaic::driver::project_paths;
using mosaic::driver::run_command;
using mosaic::driver::TestFormat;
using mosaic::driver::usage;

}

int main(int argc, char** argv) {
    if (argc < 2) {
        return usage();
    }

    const std::string_view command = argv[1];
    if (command == "--version" || command == "-version") {
        if (argc != 2) {
            return usage();
        }
        const mosaic::toolchain::ToolchainInfo& toolchain = mosaic::toolchain::info();
        std::cout << "mosaic " << MOSAIC_VERSION << '\n';
        std::cout << "embedded llvm/clang " << toolchain.version << " (" << toolchain.id << ")\n";
        std::cout << "resource headers " << toolchain.resource_dir << '\n';
        return exit_ok;
    }
    if (command == "lsp") {
        if (argc != 2) {
            return usage();
        }
        return mosaic::lsp::run_stdio();
    }
    if (command == "mcp") {
        if (argc != 2) {
            return usage();
        }
        return mosaic::mcp::run_stdio();
    }
    if (command == "check") {
        MirMode mode{.ownership = true};
        mosaic::driver::DiagnosticFormat format = mosaic::driver::DiagnosticFormat::Human;
        bool watch = false;
        int watch_interval_ms = 200;
        int jobs = 0;
        std::string target;
        std::string sysroot;
        std::vector<std::string> paths;
        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "--verify-each") {
                mode.verify = true;
            } else if (argument == "--bce-report") {
                mode.bce_report = true;
            } else if (argument == "--trust-report") {
                mode.trust_report = true;
            } else if (argument == "--contract" && i + 1 < argc) {
                mode.contracts.emplace_back(argv[++i]);
            } else if (argument.starts_with("--contract=")) {
                mode.contracts.emplace_back(argument.substr(11));
            } else if (argument == "--watch") {
                watch = true;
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
                const auto parsed_jobs =
                    std::from_chars(value.data(), value.data() + value.size(), jobs);
                if (parsed_jobs.ec != std::errc{} ||
                    parsed_jobs.ptr != value.data() + value.size() || jobs < 1) {
                    std::cerr << "error: --jobs expects a positive integer\n";
                    return exit_usage;
                }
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
            return check_watch_command(
                paths,
                mode,
                format,
                target,
                sysroot,
                watch_interval_ms,
                jobs
            );
        }
        return check_command(paths, mode, format, target, sysroot, jobs);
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
    if (command == "expand") {
        std::string type_name;
        std::string target;
        std::string sysroot;
        std::vector<std::string> paths;
        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "--target" && i + 1 < argc) {
                target = argv[++i];
            } else if (argument.starts_with("--target=")) {
                target = std::string(argument.substr(9));
            } else if (argument == "--sysroot" && i + 1 < argc) {
                sysroot = argv[++i];
            } else if (argument.starts_with("--sysroot=")) {
                sysroot = std::string(argument.substr(10));
            } else if (type_name.empty()) {
                type_name = std::string(argument);
            } else {
                paths.emplace_back(argument);
            }
        }
        if (type_name.empty()) {
            return usage();
        }
        if (paths.empty()) {
            paths = project_paths();
            if (paths.empty()) {
                return exit_failure;
            }
        }
        return mosaic::driver::expand_command(type_name, paths, target, sysroot);
    }
    if (command == "c-analyze") {
        return mosaic::driver::c_analyze_command(
            std::vector<std::string>(argv + 2, argv + argc),
            std::cout
        );
    }
    if (command == "c-contract") {
        return mosaic::driver::c_contract_command(
            std::vector<std::string>(argv + 2, argv + argc),
            std::cout
        );
    }
    if (command == "audit") {
        return mosaic::driver::audit_command(
            std::vector<std::string>(argv + 2, argv + argc),
            std::cout
        );
    }
    if (command == "doctor") {
        return mosaic::driver::doctor_command(
            std::vector<std::string>(argv + 2, argv + argc),
            std::cout
        );
    }
    if (command == "cc") {
        return mosaic::driver::cc_command(std::vector<std::string>(argv + 2, argv + argc));
    }
    if (command == "fetch-msvc-sdk") {
        return mosaic::driver::msvc_sdk_command(
            std::vector<std::string>(argv + 2, argv + argc),
            std::cout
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
        TestFormat format = TestFormat::Human;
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
            } else if (argument == "--format=json") {
                format = TestFormat::Json;
            } else if (argument == "--format=human") {
                format = TestFormat::Human;
            } else if (argument.starts_with("--format=")) {
                std::cerr << "error: unsupported --format '" << argument.substr(9)
                          << "'; supported formats: human, json\n";
                return exit_usage;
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
            filter,
            format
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
        bool debug = false;
        bool paranoid = false;
        int watch_interval_ms = 200;
        int jobs = 0;
        std::string target;
        std::string sysroot;
        std::vector<std::string> paths;
        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "--trace") {
                trace = true;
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
                const auto parsed_jobs =
                    std::from_chars(value.data(), value.data() + value.size(), jobs);
                if (parsed_jobs.ec != std::errc{} ||
                    parsed_jobs.ptr != value.data() + value.size() || jobs < 1) {
                    std::cerr << "error: --jobs expects a positive integer\n";
                    return exit_usage;
                }
            } else if (argument == "--paranoid") {
                paranoid = true;
            } else if (argument == "--debug") {
                debug = true;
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
                    .jobs = jobs,
                }
            );
        }
        if (debug) {
            mosaic::driver::CArguments arguments;
            arguments.paths = paths;
            arguments.via_c = true;
            arguments.debug = true;
            arguments.target = target;
            arguments.sysroot = sysroot;
            arguments.jobs = jobs;
            return mosaic::driver::build_command(arguments);
        }
        return run_command(paths, trace, paranoid, target, sysroot, jobs);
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
    if (command == "demangle") {
        if (argc != 3) {
            std::cerr << "error: demangle needs exactly one symbol\n";
            return exit_usage;
        }
        return mosaic::driver::demangle_command(argv[2]);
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
