#include "c_backend.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <random>
#include <set>

#include "abi/abi.hpp"
#include "cache.hpp"
#include "check.hpp"
#include "emit.hpp"
#include "lower/lower.hpp"
#include "pipeline.hpp"
#include "source_io.hpp"
#include "toolchain.hpp"

namespace mosaic::driver {

namespace {

bool lower_and_check(Compilation& compilation, mir::Mir& mir) {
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

bool prepare_mir(
    Compilation& compilation,
    const std::vector<std::string>& paths,
    mir::Mir& mir,
    std::string_view target,
    std::string_view sysroot
) {
    compilation.target = std::string(target);
    compilation.sysroot = std::string(sysroot);

    if (!analyze(compilation, paths)) {
        return false;
    }

    return lower_and_check(compilation, mir);
}

std::vector<std::string> linker_flags() {
    const char* setting = std::getenv("MOSAIC_USE_LLD");
    if (setting != nullptr && std::string_view(setting) == "off") {
        return {};
    }
    if (has_lld()) {
        return {"-fuse-ld=lld"};
    }
    return {};
}

long long
elapsed_ms(std::chrono::steady_clock::time_point from, std::chrono::steady_clock::time_point to) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count();
}

std::vector<std::string> target_flags(const CArguments& arguments) {
    std::vector<std::string> flags;

    if (!arguments.target.empty()) {
        flags.push_back("--target=" + arguments.target);
    }
    if (!arguments.sysroot.empty()) {
        flags.push_back("--sysroot=" + arguments.sysroot);
    }
    return flags;
}

enum class ObjectLookup : std::uint8_t {
    Hit,
    Miss,
    Failed,
};

ObjectLookup
load_object(const DriverCache& cache, std::string_view key, const std::string& object) {
    const std::optional<std::string> bytes = cache.load_object(key);
    if (!bytes) {
        return ObjectLookup::Miss;
    }
    return write_file(object, *bytes) ? ObjectLookup::Hit : ObjectLookup::Failed;
}

void remember_object(const DriverCache& cache, std::string_view key, const std::string& object) {
    std::string bytes;
    if (read_file(object, bytes)) {
        static_cast<void>(cache.store_object(key, bytes));
    }
}

}

std::optional<GeneratedC> generate_c(
    const std::vector<std::string>& paths,
    bool library,
    std::string_view target,
    std::string_view sysroot
) {
    Compilation compilation;
    compilation.target = std::string(target);
    compilation.sysroot = std::string(sysroot);

    if (!analyze(compilation, paths)) {
        return std::nullopt;
    }

    std::optional<DriverCache> cache;
    std::string key;
    if (!compilation.diagnostics.has_errors()) {
        cache = DriverCache::open();
        if (cache) {
            key = generated_c_key(compilation, library);
            if (std::optional<std::string> cached = cache->load(key)) {
                return GeneratedC{
                    .text = std::move(*cached),
                    .include_dirs = compilation.set.include_dirs,
                    .defines = compilation.set.defines,
                    .standard = compilation.set.standard,
                    .units = compilation.set.c_units,
                };
            }
        }
    }

    mir::Mir mir;
    if (!lower_and_check(compilation, mir)) {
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

    if (cache) {
        static_cast<void>(cache->store(key, text));
    }

    return GeneratedC{
        .text = std::move(text),
        .include_dirs = compilation.set.include_dirs,
        .defines = compilation.set.defines,
        .standard = compilation.set.standard,
        .units = compilation.set.c_units,
    };
}

std::optional<cgen::SplitC> generate_c_modules(
    const std::vector<std::string>& paths,
    bool library,
    std::string_view target,
    std::string_view sysroot
) {
    Compilation compilation;
    mir::Mir mir;
    if (!prepare_mir(compilation, paths, mir, target, sysroot)) {
        return std::nullopt;
    }

    const mir::Env env{
        .package = compilation.resolved.package,
        .typed = compilation.typed,
        .interner = compilation.interner,
    };

    cgen::SplitC out;
    const cgen::Options options{.library = library, .includes = compilation.set.includes};
    const auto emitted = cgen::emit_c_modules(mir, env, compilation.sources, options, out);
    if (!emitted) {
        std::cerr << "error[" << emitted.error().code << "]: " << emitted.error().message << '\n';
        return std::nullopt;
    }
    return out;
}

std::string module_file_name(std::string_view path) {
    std::string name = "module_";
    for (const char character : path) {
        const bool word = (character >= '0' && character <= '9') ||
            (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
            character == '_';
        name.push_back(word ? character : '_');
    }

    std::uint64_t hash = 1469598103934665603ULL;
    for (const char character : path) {
        hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(character));
        hash *= 1099511628211ULL;
    }

    name += '_';
    name += std::format("{:016x}", hash);
    return name;
}

int emit_split(const cgen::SplitC& split, const std::string& destination) {
    std::error_code error;
    std::filesystem::create_directories(destination, error);
    if (error) {
        std::cerr << "error: cannot create " << destination << '\n';
        return exit_failure;
    }

    const std::filesystem::path directory(destination);
    const auto write = [&](const std::string& name, std::string_view text) {
        const std::filesystem::path path = directory / name;
        if (!write_file(path.string(), std::string(text))) {
            std::cerr << "error: cannot write " << path.string() << '\n';
            return false;
        }
        return true;
    };

    if (!write("shared.c", split.shared)) {
        return exit_failure;
    }

    std::vector<std::string> includes{"shared.c"};
    for (const cgen::ModuleC& module : split.modules) {
        const std::string name = module_file_name(module.path) + ".c";
        if (!write(name, module.text)) {
            return exit_failure;
        }
        includes.push_back(name);
    }

    if (!split.exports.empty()) {
        if (!write("exports.c", split.exports)) {
            return exit_failure;
        }
        includes.push_back("exports.c");
    }

    std::string program;
    for (const std::string& include : includes) {
        program += "#include \"";
        program += include;
        program += "\"\n";
    }

    if (!write("program.c", program)) {
        return exit_failure;
    }
    return exit_ok;
}

int emit_c_command(const CArguments& arguments) {
    if (arguments.paths.empty() || !arguments.valid) {
        return exit_usage;
    }

    if (!arguments.split.empty()) {
        const auto split = generate_c_modules(
            arguments.paths,
            arguments.library,
            arguments.target,
            arguments.sysroot
        );
        if (!split) {
            return exit_failure;
        }
        return emit_split(*split, arguments.split);
    }

    const auto generated =
        generate_c(arguments.paths, arguments.library, arguments.target, arguments.sysroot);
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
    if (!prepare_mir(compilation, arguments.paths, mir, arguments.target, arguments.sysroot)) {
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

void append_unique(std::vector<std::string>& target, const std::vector<std::string>& values) {
    for (const std::string& value : values) {
        if (std::ranges::find(target, value) == target.end()) {
            target.push_back(value);
        }
    }
}

std::vector<std::string> library_flags(const std::vector<CImportUnit>& units) {
    std::vector<std::string> flags;
    for (const CImportUnit& unit : units) {
        append_unique(flags, unit.flags);
    }
    return flags;
}

std::vector<std::string> library_link_flags(const std::vector<CImportUnit>& units) {
    std::vector<std::string> flags;
    for (const CImportUnit& unit : units) {
        append_unique(flags, unit.link_flags);
    }
    return flags;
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

    const auto started = std::chrono::steady_clock::now();
    const auto generated = generate_c(arguments.paths, false, arguments.target, arguments.sysroot);
    const auto generated_at = std::chrono::steady_clock::now();
    if (!generated) {
        return exit_failure;
    }

    auto compiled_at = generated_at;
    auto linked_at = generated_at;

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
    const std::optional<DriverCache> cache = DriverCache::open();

    std::vector<std::string> flags = arguments.flags;
    const std::vector<std::string> target_options = target_flags(arguments);
    const std::vector<std::string> link_options = linker_flags();
    flags.insert(flags.end(), target_options.begin(), target_options.end());

    std::vector<std::string> single_flags = flags;
    single_flags.insert(single_flags.end(), link_options.begin(), link_options.end());
    for (const std::string& define : generated->defines) {
        flags.push_back("-D" + define);
    }
    for (const std::string& directory : generated->include_dirs) {
        flags.push_back("-I" + directory);
    }

    const std::vector<std::string> compile_options = library_flags(generated->units);
    const std::vector<std::string> unit_link_options = library_link_flags(generated->units);
    append_unique(flags, compile_options);

    std::vector<std::string> key_flags = arguments.flags;
    append_unique(key_flags, compile_options);

    const bool has_c_sources = !generated->units.empty();
    const std::string main_object = (scratch / "program.o").string();

    if (!cache) {
        if (!write_file(source, generated->text)) {
            std::cerr << "error: cannot write " << source << '\n';
        } else {
            auto command = has_c_sources
                ? object_command(*compiler, source, main_object, generated->standard, flags)
                : compile_command(*compiler, source, executable, generated->standard, single_flags);
            result = run_process(command);

            if (result == 0 && has_c_sources) {
                std::vector<std::string> objects{main_object};
                std::set<std::string> compiled;
                std::size_t index = 0;

                for (const CImportUnit& unit : generated->units) {
                    std::vector<std::string> unit_flags = arguments.flags;
                    unit_flags
                        .insert(unit_flags.end(), target_options.begin(), target_options.end());
                    for (const std::string& flag : unit.flags) {
                        unit_flags.push_back(flag);
                    }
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

                compiled_at = std::chrono::steady_clock::now();
                if (result == 0) {
                    std::vector<std::string> link_flags = target_options;
                    link_flags.insert(link_flags.end(), link_options.begin(), link_options.end());
                    append_unique(link_flags, unit_link_options);
                    result = run_process(link_command(*compiler, objects, executable, link_flags));
                }
                linked_at = std::chrono::steady_clock::now();
            }
        }
    } else {
        // NOTE: `-MM` omits system headers, so editing one still reuses a cached object.
        // NOTE: if the preprocessor run fails the key falls back to source-only, as before.
        if (!write_file(source, generated->text)) {
            std::cerr << "error: cannot write " << source << '\n';
        } else {
            std::vector<HeaderFile> headers;
            if (auto collected =
                    header_dependencies(*compiler, flags, generated->standard, source)) {
                headers = std::move(*collected);
            }

            const std::string main_key = object_key(
                ObjectKey{
                    .compiler = *compiler,
                    .flags = key_flags,
                    .standard = generated->standard,
                    .defines = generated->defines,
                    .include_dirs = generated->include_dirs,
                    .target = arguments.target,
                    .sysroot = arguments.sysroot,
                    .source_path = "program.c",
                    .source_contents = generated->text,
                    .headers = std::move(headers),
                }
            );

            const ObjectLookup lookup = load_object(*cache, main_key, main_object);
            if (lookup == ObjectLookup::Hit) {
                result = exit_ok;
            } else if (lookup == ObjectLookup::Failed) {
                std::cerr << "error: cannot write " << main_object << '\n';
            } else {
                result = run_process(
                    object_command(*compiler, source, main_object, generated->standard, flags)
                );
                if (result == 0) {
                    remember_object(*cache, main_key, main_object);
                }
            }
        }

        if (result == 0) {
            std::vector<std::string> objects{main_object};
            std::set<std::string> compiled;
            std::size_t index = 0;

            for (const CImportUnit& unit : generated->units) {
                std::vector<std::string> unit_flags = arguments.flags;
                unit_flags.insert(unit_flags.end(), target_options.begin(), target_options.end());
                for (const std::string& flag : unit.flags) {
                    unit_flags.push_back(flag);
                }
                for (const std::string& define : unit.defines) {
                    unit_flags.push_back("-D" + define);
                }
                for (const std::string& directory : unit.include_dirs) {
                    unit_flags.push_back("-I" + directory);
                }

                std::vector<std::string> unit_key_flags = key_flags;
                append_unique(unit_key_flags, unit.flags);

                for (const std::string& input : unit.sources) {
                    if (!compiled.insert(input).second) {
                        continue;
                    }

                    std::string contents;
                    const bool readable = read_file(input, contents);
                    const std::string object =
                        (scratch / std::format("unit_{}.o", index++)).string();

                    int unit_result = exit_failure;
                    if (!readable) {
                        unit_result = run_process(
                            object_command(*compiler, input, object, unit.standard, unit_flags)
                        );
                    } else {
                        std::vector<HeaderFile> headers;
                        if (auto collected =
                                header_dependencies(*compiler, unit_flags, unit.standard, input)) {
                            headers = std::move(*collected);
                        }

                        const std::string unit_key = object_key(
                            ObjectKey{
                                .compiler = *compiler,
                                .flags = unit_key_flags,
                                .standard = unit.standard,
                                .defines = unit.defines,
                                .include_dirs = unit.include_dirs,
                                .target = arguments.target,
                                .sysroot = arguments.sysroot,
                                .source_path = input,
                                .source_contents = std::move(contents),
                                .headers = std::move(headers),
                            }
                        );

                        const ObjectLookup unit_lookup = load_object(*cache, unit_key, object);
                        if (unit_lookup == ObjectLookup::Hit) {
                            unit_result = exit_ok;
                        } else if (unit_lookup == ObjectLookup::Failed) {
                            std::cerr << "error: cannot write " << object << '\n';
                        } else {
                            unit_result = run_process(
                                object_command(*compiler, input, object, unit.standard, unit_flags)
                            );
                            if (unit_result == 0) {
                                remember_object(*cache, unit_key, object);
                            }
                        }
                    }

                    result = unit_result;
                    if (result != 0) {
                        break;
                    }
                    objects.push_back(object);
                }
                if (result != 0) {
                    break;
                }
            }

            compiled_at = std::chrono::steady_clock::now();
            if (result == 0) {
                std::vector<std::string> link_flags = target_options;
                link_flags.insert(link_flags.end(), link_options.begin(), link_options.end());
                append_unique(link_flags, unit_link_options);
                result = run_process(link_command(*compiler, objects, executable, link_flags));
            }
            linked_at = std::chrono::steady_clock::now();
        }
    }

    if (arguments.timings) {
        std::cerr << "timings:\n"
                  << "  generate-c: " << elapsed_ms(started, generated_at) << " ms\n"
                  << "  compile: " << elapsed_ms(generated_at, compiled_at) << " ms\n"
                  << "  link: " << elapsed_ms(compiled_at, linked_at) << " ms\n"
                  << "  total: " << elapsed_ms(started, linked_at) << " ms\n";
    }

    if (result != 0) {
        std::cerr << "error: the C compiler failed\n";
        result = exit_failure;
    } else if (arguments.via_c) {
        result = run_process({executable});
    }

    std::filesystem::remove_all(scratch, error);
    return result;
}

}
