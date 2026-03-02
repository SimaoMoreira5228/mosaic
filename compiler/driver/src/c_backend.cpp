#include "c_backend.hpp"

#include <filesystem>
#include <format>
#include <iostream>
#include <random>
#include <set>

#include "abi/abi.hpp"
#include "check.hpp"
#include "emit.hpp"
#include "lower/lower.hpp"
#include "pipeline.hpp"
#include "toolchain.hpp"

namespace mosaic::driver {

namespace {

bool prepare_mir(Compilation& compilation, const std::vector<std::string>& paths, mir::Mir& mir) {
    if (!analyze(compilation, paths)) {
        return false;
    }

    const mir::Env env{
        .package = compilation.resolved.package,
        .typed = compilation.typed,
        .interner = compilation.interner,
    };

    if (!compilation.diagnostics.has_errors()) {
        mir = mir::lower_package(
            compilation.resolved,
            compilation.typed,
            compilation.interner,
            compilation.diagnostics,
            compilation.sources
        );
    }

    if (!compilation.diagnostics.has_errors()) {
        static_cast<void>(own::check(mir, env, compilation.diagnostics, own::Options{}));
    }

    print_diagnostics(compilation);
    return !compilation.diagnostics.has_errors();
}

}

std::optional<GeneratedC> generate_c(const std::vector<std::string>& paths, bool library) {
    Compilation compilation;
    mir::Mir mir;
    if (!prepare_mir(compilation, paths, mir)) {
        return std::nullopt;
    }

    const mir::Env env{
        .package = compilation.resolved.package,
        .typed = compilation.typed,
        .interner = compilation.interner,
    };

    std::string text;
    const cgen::Options options{.library = library, .includes = compilation.set.includes};
    const auto emitted = cgen::emit_c(mir, env, compilation.sources, options, text);
    if (!emitted) {
        std::cerr << "error[" << emitted.error().code << "]: " << emitted.error().message << '\n';
        return std::nullopt;
    }
    return GeneratedC{
        .text = std::move(text),
        .include_dirs = compilation.set.include_dirs,
        .defines = compilation.set.defines,
        .standard = compilation.set.standard,
        .units = compilation.set.c_units,
    };
}

int emit_c_command(const CArguments& arguments) {
    if (arguments.paths.empty() || !arguments.valid) {
        return exit_usage;
    }

    const auto generated = generate_c(arguments.paths, arguments.library);
    if (!generated) {
        return exit_failure;
    }

    if (arguments.output.empty()) {
        std::cout << generated->text;
        return exit_ok;
    }

    if (!write_file(arguments.output, generated->text)) {
        std::cerr << "error: cannot write " << arguments.output << '\n';
        return exit_failure;
    }
    return exit_ok;
}

int emit_header_command(const CArguments& arguments) {
    if (arguments.paths.empty() || !arguments.valid) {
        return exit_usage;
    }

    Compilation compilation;
    mir::Mir mir;
    if (!prepare_mir(compilation, arguments.paths, mir)) {
        return exit_failure;
    }

    const mir::Env env{
        .package = compilation.resolved.package,
        .typed = compilation.typed,
        .interner = compilation.interner,
    };

    std::string text;
    const auto emitted = cgen::emit_header(mir, env, text);
    if (!emitted) {
        std::cerr << "error[" << emitted.error().code << "]: " << emitted.error().message << '\n';
        return exit_failure;
    }

    if (arguments.output.empty()) {
        std::cout << text;
        return exit_ok;
    }

    if (!write_file(arguments.output, text)) {
        std::cerr << "error: cannot write " << arguments.output << '\n';
        return exit_failure;
    }
    return exit_ok;
}

int build_command(const CArguments& arguments) {
    const bool needs_output = !arguments.via_c && arguments.output.empty();
    if (arguments.paths.empty() || !arguments.valid || needs_output) {
        return exit_usage;
    }

    const auto compiler = find_c_compiler(arguments.compiler);
    if (!compiler) {
        std::cerr << "error: no C compiler found (set $CC or install cc, clang or gcc)\n";
        return exit_failure;
    }

    const auto generated = generate_c(arguments.paths, false);
    if (!generated) {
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

    if (!write_file(source, generated->text)) {
        std::cerr << "error: cannot write " << source << '\n';
    } else {
        std::vector<std::string> flags = arguments.flags;
        for (const std::string& define : generated->defines) {
            flags.push_back("-D" + define);
        }
        for (const std::string& directory : generated->include_dirs) {
            flags.push_back("-I" + directory);
        }

        const bool has_c_sources = !generated->units.empty();
        const std::string main_object = (scratch / "program.o").string();

        auto command = has_c_sources
            ? object_command(*compiler, source, main_object, generated->standard, flags)
            : compile_command(*compiler, source, executable, generated->standard, flags);
        result = run_process(command);

        if (result == 0 && has_c_sources) {
            std::vector<std::string> objects{main_object};
            std::set<std::string> compiled;
            std::size_t index = 0;

            for (const CImportUnit& unit : generated->units) {
                std::vector<std::string> unit_flags = arguments.flags;
                for (const std::string& define : unit.defines) {
                    unit_flags.push_back("-D" + define);
                }
                for (const std::string& directory : unit.include_dirs) {
                    unit_flags.push_back("-I" + directory);
                }

                for (const std::string& input : unit.sources) {
                    if (!compiled.insert(input).second) {
                        continue;
                    }

                    const std::string object =
                        (scratch / std::format("unit_{}.o", index++)).string();
                    const auto object_build =
                        object_command(*compiler, input, object, unit.standard, unit_flags);
                    result = run_process(object_build);
                    if (result != 0) {
                        break;
                    }
                    objects.push_back(object);
                }
                if (result != 0) {
                    break;
                }
            }

            if (result == 0) {
                result = run_process(link_command(*compiler, objects, executable));
            }
        }

        if (result != 0) {
            std::cerr << "error: the C compiler failed\n";
            result = exit_failure;
        } else if (arguments.via_c) {
            result = run_process({executable});
        }
    }

    std::filesystem::remove_all(scratch, error);
    return result;
}

}
