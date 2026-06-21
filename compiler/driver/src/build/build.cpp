#include "c/backend/c_backend.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "build/cache.hpp"
#include "build/compiler.hpp"
#include "c/import/c_imports.hpp"
#include "run/pipeline.hpp"
#include "run/source_io.hpp"

namespace mosaic::driver {

namespace {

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

std::vector<HeaderFile> split_headers(const GeneratedSplit& generated) {
    std::vector<HeaderFile> headers;
    headers.push_back(HeaderFile{.path = "shared.h", .contents = generated.split.header});

    for (const std::string& header : generated.includes) {
        HeaderFile entry{.path = header, .contents = {}};
        const std::string resolved = resolve_c_header(header, generated.include_dirs);
        if (read_file(resolved, entry.contents)) {
            entry.path = resolved;
        } else {
            entry.contents = "unavailable";
        }
        headers.push_back(std::move(entry));
    }
    return headers;
}

struct TranslationUnit {
    std::string name;
    std::string_view text;
    bool function = false;
};

std::string function_file_name(std::string_view path) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const char character : path) {
        hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(character));
        hash *= 1099511628211ULL;
    }

    std::string name = "fn_";
    for (const char character : path) {
        const bool word = (character >= '0' && character <= '9') ||
            (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
            character == '_';
        name.push_back(word ? character : '_');
    }
    name += '_';
    name += std::format("{:016x}", hash);
    return name;
}

std::vector<TranslationUnit> split_translation_units(const GeneratedSplit& generated) {
    std::vector<TranslationUnit> units;
    units.push_back(TranslationUnit{.name = "shared.c", .text = generated.split.shared});

    for (const cgen::ModuleC& function : generated.split.functions) {
        units.push_back(
            TranslationUnit{
                .name = function_file_name(function.path) + ".c",
                .text = function.text,
                .function = true,
            }
        );
    }

    if (!generated.split.exports.empty()) {
        units.push_back(TranslationUnit{.name = "exports.c", .text = generated.split.exports});
    }
    return units;
}

}

int build_command(const CArguments& arguments) {
    const bool needs_output = !arguments.via_c && !arguments.tests && arguments.output.empty();
    if (arguments.paths.empty() || !arguments.valid || needs_output ||
        (arguments.shared && arguments.via_c) || (arguments.tests && arguments.via_c)) {
        return exit_usage;
    }

    const auto compiler = find_c_compiler(arguments.compiler);
    if (!compiler) {
        std::cerr << "error: no C compiler found (set $CC or install cc, clang or gcc)\n";
        return exit_failure;
    }

    const auto started = std::chrono::steady_clock::now();
    const auto generated = generate_c_modules(
        arguments.paths,
        arguments.library || arguments.shared,
        arguments.target,
        arguments.sysroot,
        arguments.tests,
        arguments.debug
    );
    const auto generated_at = std::chrono::steady_clock::now();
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

    const bool ephemeral = arguments.via_c || (arguments.tests && arguments.output.empty());
    const std::string executable = ephemeral ? (scratch / "program").string() : arguments.output;

    if (!write_file((scratch / "shared.h").string(), generated->split.header)) {
        std::cerr << "error: cannot write " << (scratch / "shared.h").string() << '\n';
        return exit_failure;
    }

    const std::vector<std::string> target_options = target_flags(arguments);
    const std::vector<std::string> link_options = linker_flags();
    const std::vector<std::string> compile_options = library_flags(generated->units);
    const std::vector<std::string> unit_link_options = library_link_flags(generated->units);

    std::vector<std::string> flags = arguments.flags;
    if (arguments.shared) {
        flags.emplace_back("-fPIC");
    }
    flags.insert(flags.end(), target_options.begin(), target_options.end());
    append_unique(flags, compile_options);
    for (const std::string& define : generated->defines) {
        flags.push_back("-D" + define);
    }
    for (const std::string& directory : generated->include_dirs) {
        flags.push_back("-I" + directory);
    }
    flags.push_back("-I" + scratch.string());

    std::vector<std::string> key_flags = arguments.flags;
    if (arguments.shared) {
        key_flags.emplace_back("-fPIC");
    }
    if (arguments.debug) {
        key_flags.emplace_back("-O0");
        key_flags.emplace_back("-g");
    }
    append_unique(key_flags, compile_options);

    const std::vector<HeaderFile> headers = split_headers(*generated);
    const std::vector<TranslationUnit> translation_units = split_translation_units(*generated);

    const std::optional<DriverCache> cache = DriverCache::open();
    std::vector<std::string> objects;
    objects.reserve(translation_units.size());

    std::size_t function_total = 0;
    std::size_t function_rebuilt = 0;
    std::size_t function_reused = 0;

    int result = exit_ok;
    for (std::size_t index = 0; index < translation_units.size(); ++index) {
        if (translation_units[index].function) {
            ++function_total;
        }
        const TranslationUnit& unit = translation_units[index];
        const std::filesystem::path source = scratch / unit.name;
        const std::string object = (scratch / std::format("unit_{}.o", index)).string();

        if (!write_file(source.string(), std::string(unit.text))) {
            std::cerr << "error: cannot write " << source.string() << '\n';
            result = exit_failure;
            break;
        }

        if (!cache) {
            if (unit.function) {
                ++function_rebuilt;
            }
            result = run_process(object_command(
                *compiler,
                source.string(),
                object,
                generated->standard,
                flags,
                arguments.debug
            ));
            if (result != 0) {
                break;
            }
            objects.push_back(object);
            continue;
        }

        const std::string key = object_key(
            ObjectKey{
                .compiler = *compiler,
                .flags = key_flags,
                .standard = generated->standard,
                .defines = generated->defines,
                .include_dirs = generated->include_dirs,
                .target = arguments.target,
                .sysroot = arguments.sysroot,
                .source_path = unit.name,
                .source_contents = std::string(unit.text),
                .headers = headers,
                .debug = arguments.debug,
            }
        );

        const ObjectLookup lookup = load_object(*cache, key, object);
        if (lookup == ObjectLookup::Failed) {
            std::cerr << "error: cannot write " << object << '\n';
            result = exit_failure;
            break;
        }
        if (lookup == ObjectLookup::Miss) {
            if (unit.function) {
                ++function_rebuilt;
            }
            result = run_process(object_command(
                *compiler,
                source.string(),
                object,
                generated->standard,
                flags,
                arguments.debug
            ));
            if (result != 0) {
                break;
            }
            remember_object(*cache, key, object);
        } else if (unit.function) {
            ++function_reused;
        }
        objects.push_back(object);
    }

    std::size_t c_source_index = 0;
    std::set<std::string> compiled_sources;
    for (const CImportUnit& unit : generated->units) {
        if (result != 0) {
            break;
        }

        std::vector<std::string> unit_flags = arguments.flags;
        if (arguments.shared) {
            unit_flags.emplace_back("-fPIC");
        }
        unit_flags.insert(unit_flags.end(), target_options.begin(), target_options.end());
        append_unique(unit_flags, unit.flags);
        for (const std::string& define : unit.defines) {
            unit_flags.push_back("-D" + define);
        }
        for (const std::string& directory : unit.include_dirs) {
            unit_flags.push_back("-I" + directory);
        }

        std::vector<std::string> unit_key_flags = arguments.flags;
        if (arguments.shared) {
            unit_key_flags.emplace_back("-fPIC");
        }
        if (arguments.debug) {
            unit_key_flags.emplace_back("-O0");
            unit_key_flags.emplace_back("-g");
        }
        append_unique(unit_key_flags, unit.flags);

        for (const std::string& input : unit.sources) {
            if (!compiled_sources.insert(input).second) {
                continue;
            }

            const std::string object =
                (scratch / std::format("import_{}.o", c_source_index++)).string();

            if (!cache) {
                result = run_process(object_command(
                    *compiler,
                    input,
                    object,
                    unit.standard,
                    unit_flags,
                    arguments.debug
                ));
                if (result != 0) {
                    break;
                }
                objects.push_back(object);
                continue;
            }

            std::string contents;
            std::vector<HeaderFile> unit_headers;
            if (read_file(input, contents)) {
                if (auto collected = header_dependencies(
                        *compiler,
                        unit_flags,
                        unit.standard,
                        input,
                        arguments.debug
                    )) {
                    unit_headers = std::move(*collected);
                }
            }

            const std::string key = object_key(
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
                    .headers = std::move(unit_headers),
                    .debug = arguments.debug,
                }
            );

            const ObjectLookup lookup = load_object(*cache, key, object);
            if (lookup == ObjectLookup::Failed) {
                std::cerr << "error: cannot write " << object << '\n';
                result = exit_failure;
                break;
            }
            if (lookup == ObjectLookup::Miss) {
                result = run_process(object_command(
                    *compiler,
                    input,
                    object,
                    unit.standard,
                    unit_flags,
                    arguments.debug
                ));
                if (result != 0) {
                    break;
                }
                remember_object(*cache, key, object);
            }
            objects.push_back(object);
        }
    }

    const auto compiled_at = std::chrono::steady_clock::now();

    if (result == 0) {
        std::vector<std::string> link_flags = target_options;
        link_flags.insert(link_flags.end(), link_options.begin(), link_options.end());
        if (arguments.debug) {
            link_flags.emplace_back("-g");
        }
        if (arguments.shared) {
            link_flags.emplace_back("-shared");
            link_flags.emplace_back("-fPIC");
        }
        append_unique(link_flags, unit_link_options);
        result = run_process(link_command(*compiler, objects, executable, link_flags));
    }

    const auto linked_at = std::chrono::steady_clock::now();

    if (arguments.timings) {
        std::cerr << "timings:\n"
                  << "  generate-c: " << elapsed_ms(started, generated_at) << " ms\n"
                  << "  compile: " << elapsed_ms(generated_at, compiled_at) << " ms\n"
                  << "  link: " << elapsed_ms(compiled_at, linked_at) << " ms\n"
                  << "  total: " << elapsed_ms(started, linked_at) << " ms\n"
                  << "  functions: " << function_total << " total, " << function_reused
                  << " reused, " << function_rebuilt << " rebuilt\n";
    }

    if (result != 0) {
        std::cerr << "error: the C compiler failed\n";
        result = exit_failure;
    } else if ((arguments.via_c || arguments.tests) && arguments.run_output) {
        result = run_process({executable});
    }

    std::filesystem::remove_all(scratch, error);
    return result;
}

}
