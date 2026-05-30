#include "test_runner.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "c_backend.hpp"
#include "check.hpp"
#include "lower/lower.hpp"
#include "pipeline.hpp"
#include "run.hpp"
#include "toolchain.hpp"

namespace mosaic::driver {

namespace {

struct TestCase {
    std::uint32_t body = 0;
    std::string module;
    std::string name;
};

bool matches_filter(std::string_view module, std::string_view name, std::string_view filter) {
    if (filter.empty()) {
        return true;
    }
    return module.find(filter) != std::string_view::npos ||
        name.find(filter) != std::string_view::npos;
}

std::vector<TestCase> collect_tests(const Compilation& compilation, const mir::Mir& mir) {
    std::vector<TestCase> tests;

    for (std::uint32_t index = 0; index < mir.bodies.size(); ++index) {
        const mir::Body& body = mir.bodies[index];
        if (body.kind != mir::BodyKind::Test ||
            body.unit >= compilation.resolved.package.units.size()) {
            continue;
        }

        const sema::Package& package = compilation.resolved.package;
        const sema::ModuleId module = package.unit_modules[body.unit];
        tests.push_back(
            TestCase{
                .body = index,
                .module = std::string(compilation.interner.resolve(package.modules[module].path)),
                .name = std::string(compilation.interner.resolve(body.name)),
            }
        );
    }

    std::ranges::sort(tests, [](const TestCase& left, const TestCase& right) {
        return std::pair(left.module, left.name) < std::pair(right.module, right.name);
    });
    return tests;
}

void print_captured(const std::string& text, std::string_view label) {
    if (text.empty()) {
        return;
    }

    std::cerr << "  " << label << ":\n";
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        std::cerr << "    " << line << '\n';
    }
}

}

int run_interp_tests(
    const std::vector<std::string>& paths,
    bool trace,
    std::string_view target,
    std::string_view sysroot,
    std::string_view filter
) {
    Compilation compilation;
    compilation.target = std::string(target);
    compilation.sysroot = std::string(sysroot);

    const std::vector<std::string> sources = expand_paths(paths);
    if (!analyze(compilation, sources)) {
        print_diagnostics(compilation);
        return exit_failure;
    }

    if (compilation.diagnostics.has_errors()) {
        print_diagnostics(compilation);
        return exit_failure;
    }

    const mir::Mir mir = mir::lower_package(
        compilation.resolved,
        compilation.typed,
        compilation.interner,
        compilation.diagnostics,
        compilation.sources
    );

    const mir::Env env{
        .package = compilation.resolved.package,
        .typed = compilation.typed,
        .interner = compilation.interner,
    };

    static_cast<void>(
        own::check(mir, env, compilation.diagnostics, own::Options{.validate = true})
    );

    print_diagnostics(compilation);
    if (compilation.diagnostics.has_errors()) {
        return exit_failure;
    }

    std::vector<TestCase> tests = collect_tests(compilation, mir);
    std::erase_if(tests, [&](const TestCase& test) {
        return !matches_filter(test.module, test.name, filter);
    });
    if (tests.empty()) {
        std::cout << "no tests found\n";
        return exit_ok;
    }

    std::size_t passed = 0;
    std::size_t failed = 0;

    for (const TestCase& test : tests) {
        std::ostringstream output;
        std::ostringstream errors;
        const interp::Streams streams{.out = output, .err = errors};

        const interp::Outcome outcome = interp::run_body(
            mir,
            env,
            compilation.sources,
            test.body,
            interp::Options{.trace = trace},
            streams
        );

        const bool ok = outcome.halt == interp::Halt::Exited && outcome.exit_code == 0;
        std::cout << "test " << test.module << "::" << test.name
                  << (ok ? " ... ok\n" : " ... FAILED\n");

        if (ok) {
            ++passed;
            continue;
        }

        ++failed;
        print_captured(output.str(), "stdout");
        print_captured(errors.str(), "stderr");
    }

    std::cout << '\n'
              << (passed + failed) << " test" << (passed + failed == 1 ? "" : "s") << ": " << passed
              << " passed, " << failed << " failed\n";

    return failed == 0 ? exit_ok : exit_failure;
}

namespace {

int run_native_tests(
    const std::vector<std::string>& paths,
    std::string_view target,
    std::string_view sysroot,
    std::string_view filter
) {
    std::random_device entropy;
    std::error_code error;
    const std::filesystem::path scratch = std::filesystem::temp_directory_path(error) /
        ("mosaic-tests-" + std::to_string(entropy()) + std::to_string(entropy()));
    std::filesystem::create_directories(scratch, error);
    if (error) {
        std::cerr << "error: cannot create the test scratch directory\n";
        return exit_failure;
    }

    const std::string binary = (scratch / "tests").string();
    CArguments arguments;
    arguments.paths = expand_paths(paths);
    arguments.tests = true;
    arguments.output = binary;
    arguments.run_output = false;
    arguments.target = std::string(target);
    arguments.sysroot = std::string(sysroot);

    const int built = build_command(arguments);
    if (built != exit_ok) {
        std::filesystem::remove_all(scratch, error);
        return built;
    }

    const std::string list_path = (scratch / "list.txt").string();
    if (run_process({binary, "--list", list_path}) != 0) {
        std::cerr << "error: the test binary could not list its cases\n";
        std::filesystem::remove_all(scratch, error);
        return exit_failure;
    }

    std::vector<std::pair<std::string, std::string>> tests;
    std::ifstream list(list_path);
    std::string line;
    while (std::getline(list, line)) {
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos) {
            continue;
        }
        tests.emplace_back(line.substr(0, tab), line.substr(tab + 1));
    }
    std::erase_if(tests, [&](const auto& test) {
        return !matches_filter(test.first, test.second, filter);
    });

    if (tests.empty()) {
        std::cout << "no tests found\n";
        std::filesystem::remove_all(scratch, error);
        return exit_ok;
    }

    std::size_t passed = 0;
    std::size_t failed = 0;

    for (std::size_t index = 0; index < tests.size(); ++index) {
        const int code = run_process({binary, "--case", std::to_string(index)});
        if (code == 0) {
            ++passed;
            continue;
        }
        if (code == 1) {
            ++failed;
            continue;
        }

        std::cout << "test " << tests[index].first << "::" << tests[index].second
                  << " ... FAILED (exit " << code << ")\n";
        ++failed;
    }

    std::cout << '\n'
              << tests.size() << " test" << (tests.size() == 1 ? "" : "s") << ": " << passed
              << " passed, " << failed << " failed\n";

    std::filesystem::remove_all(scratch, error);
    return failed == 0 ? exit_ok : exit_failure;
}

}

int test_command(
    const std::vector<std::string>& paths,
    bool trace,
    std::string_view target,
    std::string_view sysroot,
    bool interp,
    std::string_view filter
) {
    if (interp) {
        return run_interp_tests(paths, trace, target, sysroot, filter);
    }

    if (trace) {
        std::cerr << "error: --trace needs --interp\n";
        return exit_usage;
    }

    return run_native_tests(paths, target, sysroot, filter);
}

}
