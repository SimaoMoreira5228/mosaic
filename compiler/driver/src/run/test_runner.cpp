#include "run/test_runner.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "build/compiler.hpp"
#include "c/backend/c_backend.hpp"
#include "check.hpp"
#include "diagnostics/diagnostics_json.hpp"
#include "lower/lower.hpp"
#include "run.hpp"
#include "run/foreign.hpp"
#include "run/pipeline.hpp"

#ifndef _WIN32
extern char** environ;
#endif

namespace mosaic::driver {

namespace {

struct TestCase {
    std::uint32_t body = 0;
    std::string module;
    std::string name;
};

struct NativeCase {
    std::size_t index = 0;
    std::string module;
    std::string name;
};

enum class CaseStatus : std::uint8_t {
    Passed,
    Failed,
    Crashed,
};

bool matches_filter(std::string_view module, std::string_view name, std::string_view filter) {
    if (filter.empty()) {
        return true;
    }
    return module.find(filter) != std::string_view::npos ||
        name.find(filter) != std::string_view::npos;
}

std::string_view status_name(CaseStatus status) {
    switch (status) {
    case CaseStatus::Passed:
        return "passed";
    case CaseStatus::Failed:
        return "failed";
    case CaseStatus::Crashed:
        return "crashed";
    }
    return "failed";
}

CaseStatus native_status(int exit_code) {
    if (exit_code == 0) {
        return CaseStatus::Passed;
    }
    return exit_code == 1 ? CaseStatus::Failed : CaseStatus::Crashed;
}

CaseStatus interp_status(const interp::Outcome& outcome) {
    switch (outcome.halt) {
    case interp::Halt::Exited:
        return native_status(outcome.exit_code);
    case interp::Halt::Trapped:
        return CaseStatus::Failed;
    case interp::Halt::Faulted:
        return CaseStatus::Crashed;
    }
    return CaseStatus::Crashed;
}

void append_json_case(
    std::string& out,
    bool& first,
    std::string_view module,
    std::string_view name,
    CaseStatus status,
    int exit_code
) {
    out += first ? "\n    " : ",\n    ";
    first = false;
    out += "{\"module\": ";
    append_json_string(out, module);
    out += ", \"name\": ";
    append_json_string(out, name);
    out += ", \"status\": ";
    append_json_string(out, status_name(status));
    out += ", \"exit_code\": ";
    out += std::to_string(exit_code);
    out += '}';
}

std::string finish_json_report(
    const std::string& cases,
    bool first,
    std::size_t passed,
    std::size_t failed,
    std::size_t total
) {
    std::string out = "{\n  \"cases\": [";
    out += cases;
    out += first ? "]" : "\n  ]";
    out += ",\n  \"passed\": ";
    out += std::to_string(passed);
    out += ",\n  \"failed\": ";
    out += std::to_string(failed);
    out += ",\n  \"total\": ";
    out += std::to_string(total);
    out += "\n}\n";
    return out;
}

std::string json_test_list(const std::vector<TestCase>& tests) {
    std::string out = "{\n  \"tests\": [";
    for (std::size_t index = 0; index < tests.size(); ++index) {
        out += index == 0 ? "\n    " : ",\n    ";
        out += "{\"module\": ";
        append_json_string(out, tests[index].module);
        out += ", \"name\": ";
        append_json_string(out, tests[index].name);
        out += '}';
    }
    out += tests.empty() ? "]\n}\n" : "\n  ]\n}\n";
    return out;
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

int prepare_tests(
    const std::vector<std::string>& paths,
    std::string_view target,
    std::string_view sysroot,
    std::string_view filter,
    Compilation& compilation,
    mir::Mir& mir,
    std::vector<TestCase>& tests
) {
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

    mir = mir::lower_package(
        compilation.resolved,
        compilation.typed,
        compilation.interner,
        compilation.diagnostics,
        compilation.sources,
        compilation.set.target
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

    tests = collect_tests(compilation, mir);
    std::erase_if(tests, [&](const TestCase& test) {
        return !matches_filter(test.module, test.name, filter);
    });
    return exit_ok;
}

void print_test_name(std::string_view module, std::string_view name) {
    std::cout << module << "::" << name << '\n';
}

int list_tests(
    const std::vector<std::string>& paths,
    std::string_view target,
    std::string_view sysroot,
    std::string_view filter,
    TestFormat format
) {
    Compilation compilation;
    mir::Mir mir;
    std::vector<TestCase> tests;

    const int prepared = prepare_tests(paths, target, sysroot, filter, compilation, mir, tests);
    if (prepared != exit_ok) {
        return prepared;
    }

    if (format == TestFormat::Json) {
        std::cout << json_test_list(tests);
        return exit_ok;
    }

    if (tests.empty()) {
        std::cout << "no tests found\n";
        return exit_ok;
    }

    for (const TestCase& test : tests) {
        print_test_name(test.module, test.name);
    }
    return exit_ok;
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

std::string read_text(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return {};
    }

    std::ostringstream text;
    text << stream.rdbuf();
    return text.str();
}

std::vector<NativeCase> read_test_list(const std::string& path) {
    std::vector<NativeCase> tests;
    std::ifstream list(path);
    std::string line;
    std::size_t index = 0;
    while (std::getline(list, line)) {
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos) {
            ++index;
            continue;
        }

        tests.push_back(
            NativeCase{
                .index = index,
                .module = line.substr(0, tab),
                .name = line.substr(tab + 1),
            }
        );
        ++index;
    }
    return tests;
}

#ifndef _WIN32
int spawn_captured(
    const std::vector<std::string>& argv,
    const std::filesystem::path& output,
    const std::filesystem::path& errors
) {
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions) != 0) {
        return -1;
    }

    int status = posix_spawn_file_actions_addopen(
        &actions,
        STDOUT_FILENO,
        output.c_str(),
        O_WRONLY | O_CREAT | O_TRUNC,
        0644
    );
    if (status == 0) {
        status = posix_spawn_file_actions_addopen(
            &actions,
            STDERR_FILENO,
            errors.c_str(),
            O_WRONLY | O_CREAT | O_TRUNC,
            0644
        );
    }

    std::vector<char*> pointers;
    pointers.reserve(argv.size() + 1);
    for (const std::string& argument : argv) {
        pointers.push_back(const_cast<char*>(argument.c_str()));
    }
    pointers.push_back(nullptr);

    pid_t child = 0;
    if (status == 0) {
        status = posix_spawnp(&child, pointers[0], &actions, nullptr, pointers.data(), environ);
    }
    posix_spawn_file_actions_destroy(&actions);
    if (status != 0) {
        return -1;
    }
    return static_cast<int>(child);
}

int wait_captured(int child) {
    if (child < 0) {
        return -1;
    }

    int status = 0;
    while (waitpid(static_cast<pid_t>(child), &status, 0) < 0) {
        if (errno != EINTR) {
            return -1;
        }
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return WIFSIGNALED(status) ? 128 + WTERMSIG(status) : -1;
}
#endif

}

int run_interp_tests(
    const std::vector<std::string>& paths,
    bool trace,
    std::string_view target,
    std::string_view sysroot,
    std::string_view filter,
    TestFormat format
) {
    Compilation compilation;
    mir::Mir mir;
    std::vector<TestCase> tests;

    const int prepared = prepare_tests(paths, target, sysroot, filter, compilation, mir, tests);
    if (prepared != exit_ok) {
        return prepared;
    }

    if (tests.empty()) {
        if (format == TestFormat::Json) {
            std::cout << finish_json_report({}, true, 0, 0, 0);
        } else {
            std::cout << "no tests found\n";
        }
        return exit_ok;
    }

    const mir::Env env{
        .package = compilation.resolved.package,
        .typed = compilation.typed,
        .interner = compilation.interner,
    };

    std::string foreign_error;
    std::unique_ptr<ForeignRuntime> foreign =
        prepare_foreign_calls(compilation, mir, foreign_error);
    if (!foreign && !foreign_error.empty()) {
        std::cerr << "error: " << foreign_error << '\n';
        return exit_failure;
    }

    std::size_t passed = 0;
    std::size_t failed = 0;
    std::string cases;
    bool first_case = true;

    for (const TestCase& test : tests) {
        std::ostringstream output;
        std::ostringstream errors;
        const interp::Streams streams{.out = output, .err = errors};

        const interp::Outcome outcome = interp::run_body(
            mir,
            env,
            compilation.sources,
            test.body,
            interp::Options{
                .trace = trace,
                .foreign_calls = foreign ? foreign->calls().data() : nullptr,
                .foreign_call_count = foreign ? foreign->calls().size() : 0,
            },
            streams
        );

        const bool ok = outcome.halt == interp::Halt::Exited && outcome.exit_code == 0;
        if (format == TestFormat::Json) {
            append_json_case(
                cases,
                first_case,
                test.module,
                test.name,
                interp_status(outcome),
                outcome.exit_code
            );
        } else {
            std::cout << "test " << test.module << "::" << test.name
                      << (ok ? " ... ok\n" : " ... FAILED\n");
        }

        if (ok) {
            ++passed;
            continue;
        }

        ++failed;
        print_captured(output.str(), "stdout");
        print_captured(errors.str(), "stderr");
    }

    if (format == TestFormat::Json) {
        std::cout << finish_json_report(cases, first_case, passed, failed, tests.size());
    } else {
        std::cout << '\n'
                  << (passed + failed) << " test" << (passed + failed == 1 ? "" : "s") << ": "
                  << passed << " passed, " << failed << " failed\n";
    }

    return failed == 0 ? exit_ok : exit_failure;
}

namespace {

int run_native_tests(
    const std::vector<std::string>& paths,
    std::string_view target,
    std::string_view sysroot,
    std::string_view filter,
    int jobs,
    TestFormat format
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
    arguments.jobs = jobs;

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

    std::vector<NativeCase> tests = read_test_list(list_path);
    std::erase_if(tests, [&](const NativeCase& test) {
        return !matches_filter(test.module, test.name, filter);
    });

    if (tests.empty()) {
        if (format == TestFormat::Json) {
            std::cout << finish_json_report({}, true, 0, 0, 0);
        } else {
            std::cout << "no tests found\n";
        }
        std::filesystem::remove_all(scratch, error);
        return exit_ok;
    }

    std::size_t passed = 0;
    std::size_t failed = 0;
    std::string cases;
    bool first_case = true;

    const auto report = [&](const NativeCase& test,
                            int code,
                            const std::string& output,
                            const std::string& errors) {
        if (format == TestFormat::Json) {
            append_json_case(cases, first_case, test.module, test.name, native_status(code), code);
            if (code == 0) {
                ++passed;
            } else {
                ++failed;
            }
            std::cerr << output;
            std::cerr << errors;
            return;
        }

        if (code == 0) {
            ++passed;
        } else if (code == 1) {
            ++failed;
        } else {
            std::cout << "test " << test.module << "::" << test.name << " ... FAILED (exit " << code
                      << ")\n";
            ++failed;
        }

        std::cout << output;
        std::cout.flush();
        std::cerr << errors;
    };

#ifndef _WIN32
    struct Running {
        std::size_t test = 0;
        int child = -1;
    };

    const std::size_t limit = static_cast<std::size_t>(jobs);
    std::deque<Running> running;
    std::size_t next = 0;

    while (next < tests.size() || !running.empty()) {
        while (next < tests.size() && running.size() < limit) {
            const std::size_t position = next;
            const std::filesystem::path output =
                scratch / ("case" + std::to_string(position) + ".out");
            const std::filesystem::path errors =
                scratch / ("case" + std::to_string(position) + ".err");
            running.push_back(
                Running{
                    .test = position,
                    .child = spawn_captured(
                        {binary, "--case", std::to_string(tests[position].index)},
                        output,
                        errors
                    ),
                }
            );
            ++next;
        }

        const Running current = running.front();
        running.pop_front();

        const std::filesystem::path output =
            scratch / ("case" + std::to_string(current.test) + ".out");
        const std::filesystem::path errors =
            scratch / ("case" + std::to_string(current.test) + ".err");
        const int code = wait_captured(current.child);
        report(tests[current.test], code, read_text(output), read_text(errors));
    }
#else
    for (const NativeCase& test : tests) {
        const int code = run_process({binary, "--case", std::to_string(test.index)});
        report(test, code, {}, {});
    }
#endif

    if (format == TestFormat::Json) {
        std::cout << finish_json_report(cases, first_case, passed, failed, tests.size());
    } else {
        std::cout << '\n'
                  << tests.size() << " test" << (tests.size() == 1 ? "" : "s") << ": " << passed
                  << " passed, " << failed << " failed\n";
    }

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
    bool list,
    int jobs,
    std::string_view filter,
    TestFormat format
) {
    if (jobs < 1) {
        std::cerr << "error: --jobs expects a positive integer\n";
        return exit_usage;
    }

    if (list) {
        return list_tests(paths, target, sysroot, filter, format);
    }

    if (interp) {
        return run_interp_tests(paths, trace, target, sysroot, filter, format);
    }

    if (trace) {
        std::cerr << "error: --trace needs --interp\n";
        return exit_usage;
    }

    return run_native_tests(paths, target, sysroot, filter, jobs, format);
}

}
