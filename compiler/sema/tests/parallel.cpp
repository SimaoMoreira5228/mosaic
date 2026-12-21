#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "check/check.hpp"
#include "resolve_fixture.hpp"

namespace mosaic::sema {

namespace {

struct CheckedSnapshot {
    std::vector<std::string> diagnostics;
    std::vector<std::string> types;

    [[nodiscard]] bool operator==(const CheckedSnapshot&) const = default;
};

CheckedSnapshot run_checked(const std::vector<Source>& files, int jobs) {
    Workspace workspace(files);
    const Typed typed =
        check_package(workspace.resolved, workspace.interner, workspace.diagnostics, jobs);
    CheckedSnapshot snapshot;
    for (const base::Diagnostic& diagnostic : workspace.diagnostics.all()) {
        snapshot.diagnostics.push_back(
            std::string(diagnostic.code) + ":" + std::to_string(diagnostic.span.start) + ":" +
            diagnostic.message
        );
    }
    for (std::uint32_t unit = 0; unit < typed.units.size(); ++unit) {
        const UnitTypes& types = typed.units[unit];
        for (const TypeRef type : types.exprs) {
            snapshot.types.push_back(
                type_name(typed, workspace.resolved.package, workspace.interner, type)
            );
        }
        for (const TypeRef type : types.patterns) {
            snapshot.types.push_back(
                type_name(typed, workspace.resolved.package, workspace.interner, type)
            );
        }
        for (const TypeRef type : types.locals) {
            snapshot.types.push_back(
                type_name(typed, workspace.resolved.package, workspace.interner, type)
            );
        }
    }
    return snapshot;
}

std::vector<Source> many_functions(bool with_error) {
    std::vector<Source> files;
    files.push_back(
        Source{
            .path = "util.mos",
            .text = "module util;\n"
                    "pub fn add(a: i32, b: i32) -> i32 { return a + b; }\n"
                    "pub fn mul(a: i32, b: i32) -> i32 { return a * b; }\n"
                    "pub struct Pair { pub left: i32; pub right: i32; }\n"
                    "pub fn first(p: &Pair) -> i32 { return p.left; }\n",
        }
    );
    std::string main = "module main;\n"
                       "import util;\n";
    for (int i = 0; i < 8; ++i) {
        main += "fn f" + std::to_string(i) +
            "(x: i32) -> i32 { let p = util.Pair { left: x, right: " + std::to_string(i) +
            " }; return util.add(util.mul(x, 2), util.first(p)); }\n";
    }
    main += "fn main() { print(util.add(f0(1), f1(2))); }\n";
    if (with_error) {
        main += "fn bad() { let value: i32 = true; }\n";
        main += "fn bad2() { let value: i32 = false; }\n";
    }
    files.push_back(Source{.path = "main.mos", .text = std::move(main)});
    return files;
}

}

TEST(ParallelCheck, JobsDoNotChangeTypesOrDiagnostics) {
    const std::vector<Source> files = many_functions(false);
    const CheckedSnapshot sequential = run_checked(files, 1);
    const CheckedSnapshot parallel = run_checked(files, 4);
    EXPECT_EQ(sequential.diagnostics, parallel.diagnostics);
    EXPECT_EQ(sequential.types, parallel.types);
}

TEST(ParallelCheck, DiagnosticOrderIsDeterministic) {
    const std::vector<Source> files = many_functions(true);
    const CheckedSnapshot sequential = run_checked(files, 1);
    const CheckedSnapshot parallel = run_checked(files, 4);
    EXPECT_EQ(sequential.diagnostics, parallel.diagnostics);
    EXPECT_EQ(sequential.types, parallel.types);
    EXPECT_GE(
        std::count_if(
            sequential.diagnostics.begin(),
            sequential.diagnostics.end(),
            [](const std::string& diagnostic) {
                return diagnostic.starts_with("E-TYPE-MISMATCH");
            }
        ),
        2
    );
}

TEST(ParallelCheck, ClosureUnitsStayDeterministic) {
    const std::vector<Source> files{Source{
        .path = "closure.mos",
        .text = "module closure;\n"
                "fn apply<F: Fn(i32) -> i32>(x: i32, f: F) -> i32 { return f(x); }\n"
                "fn run(a: i32) -> i32 { return apply(a) { it + 1 }; }\n"
                "fn other(b: i32) -> i32 { return b * 2; }\n",
    }};
    const CheckedSnapshot sequential = run_checked(files, 1);
    const CheckedSnapshot parallel = run_checked(files, 4);
    EXPECT_EQ(sequential.diagnostics, parallel.diagnostics);
    EXPECT_EQ(sequential.types, parallel.types);
}

}
