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
#include "target.hpp"
#include "toolchain.hpp"
#include "toolchain/paths.hpp"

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
        const auto target = base::Target::parse(arguments.target);
        if (target) {
            flags.push_back("--target=" + target->clang_triple());
            if (target->os == base::TargetOs::Darwin && target->min_version) {
                flags.push_back("-mmacosx-version-min=" + target->min_version->text());
            }
        }
    }
    const std::string sysroot = resolve_sysroot(arguments.target, arguments.sysroot);
    if (!sysroot.empty()) {
        flags.push_back("--sysroot=" + sysroot);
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

std::optional<std::vector<HeaderFile>>
collect_embedded_headers(const std::string& source, const std::vector<std::string>& arguments) {
    const mosaic::toolchain::DependencyResult result = mosaic::toolchain::dependencies(arguments);
    if (!result.ok) {
        return std::nullopt;
    }

    std::vector<std::string> paths;
    paths.reserve(result.files.size());
    for (const std::string& path : result.files) {
        if (path != source) {
            paths.push_back(path);
        }
    }
    std::ranges::sort(paths);
    paths.erase(std::unique(paths.begin(), paths.end()), paths.end());

    std::vector<HeaderFile> headers;
    headers.reserve(paths.size());
    for (const std::string& path : paths) {
        std::string contents;
        if (!read_file(path, contents)) {
            return std::nullopt;
        }
        headers.push_back(HeaderFile{.path = path, .contents = std::move(contents)});
    }
    return headers;
}

void append_headers(std::vector<HeaderFile>& headers, std::vector<HeaderFile> extra) {
    std::set<std::string> known;
    for (const HeaderFile& header : headers) {
        known.insert(header.path);
    }
    for (HeaderFile& header : extra) {
        if (known.insert(header.path).second) {
            headers.push_back(std::move(header));
        }
    }
}

struct TranslationUnit {
    std::string name;
    std::string module;
    std::string text;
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

constexpr std::string_view shared_include = "#include \"shared.h\"\n\n";

std::string_view without_shared_include(std::string_view text) {
    if (text.starts_with(shared_include)) {
        return text.substr(shared_include.size());
    }
    return text;
}

std::vector<TranslationUnit>
split_translation_units(const GeneratedSplit& generated, CUnitMode mode, int batch_size) {
    if (mode == CUnitMode::Whole) {
        std::string text = generated.split.shared;
        for (const cgen::ModuleC& module : generated.split.modules) {
            text += without_shared_include(module.text);
        }
        if (!generated.split.exports.empty()) {
            text += without_shared_include(generated.split.exports);
        }
        return {TranslationUnit{
            .name = "program.c",
            .module = {},
            .text = std::move(text),
        }};
    }

    std::vector<TranslationUnit> units;
    units.push_back(
        TranslationUnit{
            .name = "shared.c",
            .module = {},
            .text = generated.split.shared,
        }
    );

    if (mode == CUnitMode::Batch) {
        const int limit = batch_size > 0 ? batch_size : 1;
        std::size_t index = 0;
        std::size_t batch_index = 0;
        while (index < generated.split.functions.size()) {
            const std::string module = generated.split.functions[index].module;
            std::string text(shared_include);
            int count = 0;
            while (index < generated.split.functions.size() &&
                   generated.split.functions[index].module == module && count < limit) {
                text += without_shared_include(generated.split.functions[index].text);
                ++index;
                ++count;
            }
            units.push_back(
                TranslationUnit{
                    .name = std::format("batch_{}.c", batch_index++),
                    .module = module,
                    .text = std::move(text),
                    .function = true,
                }
            );
        }
    } else {
        for (const cgen::ModuleC& function : generated.split.functions) {
            units.push_back(
                TranslationUnit{
                    .name = function_file_name(function.path) + ".c",
                    .module = function.module,
                    .text = function.text,
                    .function = true,
                }
            );
        }
    }

    if (!generated.split.exports.empty()) {
        units.push_back(
            TranslationUnit{
                .name = "exports.c",
                .module = {},
                .text = generated.split.exports,
            }
        );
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

    std::optional<base::Target> target;
    if (!arguments.target.empty()) {
        target = base::Target::parse(arguments.target);
        if (!target) {
            std::cerr << "error: unknown target '" << arguments.target << "'\n";
            return exit_usage;
        }
        if ((target->libc == base::TargetLibc::Musl || target->libc == base::TargetLibc::Mingw) &&
            resolve_sysroot(arguments.target, arguments.sysroot).empty()) {
            std::cerr << "error: no bundled sysroot for target '" << target->name()
                      << "'; set MOSAIC_SYSROOT_ROOT or pass --sysroot\n";
            return exit_failure;
        }
    }

    const char* mosaic_cc = std::getenv("MOSAIC_CC");
    const char* cc = std::getenv("CC");
    const bool explicit_external = !arguments.compiler.empty() ||
        (mosaic_cc != nullptr && *mosaic_cc != '\0') || (cc != nullptr && *cc != '\0');
    std::optional<std::vector<std::string>> compiler;
    if (explicit_external) {
        compiler = find_c_compiler(arguments.compiler);
        if (!compiler) {
            std::cerr << "error: no external C compiler found\n";
            return exit_failure;
        }
    }
    const bool embedded_compiler = !explicit_external;
    std::vector<std::string> embedded_identity;
    if (embedded_compiler) {
        embedded_identity = embedded_compiler_identity();
    }

    const auto started = std::chrono::steady_clock::now();
    const auto generated = generate_c_modules(
        arguments.paths,
        arguments.library || arguments.shared,
        arguments.target,
        arguments.sysroot,
        arguments.tests,
        arguments.debug,
        arguments.profile,
        arguments.jobs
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
    std::string pch_path;
    if (embedded_compiler) {
        pch_path = (scratch / "shared.h.pch").string();
    }

    const std::vector<std::string> target_options = target_flags(arguments);
    const std::vector<std::string> link_options = linker_flags();
    const std::vector<std::string> compile_options = library_flags(generated->units);
    const std::vector<std::string> unit_link_options = library_link_flags(generated->units);
    const bool threaded = generated->split.header.find("mo_thread_spawn(") != std::string::npos;
    const bool pthread_flag = threaded && !(target && target->os == base::TargetOs::Windows);

    std::vector<std::string> flags = arguments.flags;
    if (pthread_flag) {
        flags.emplace_back("-pthread");
    }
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

    std::vector<HeaderFile> headers = split_headers(*generated);
    const std::optional<DriverCache> cache = DriverCache::open();
    auto pch_finished = generated_at;
    long long pch_ms = 0;
    if (embedded_compiler) {
        const auto pch_started = std::chrono::steady_clock::now();
        std::vector<std::string> pch_flags;
        if (arguments.debug) {
            pch_flags.emplace_back("-O0");
            pch_flags.emplace_back("-g");
        } else {
            pch_flags.emplace_back("-O2");
        }
        pch_flags.insert(pch_flags.end(), flags.begin(), flags.end());
        pch_flags.emplace_back("-fpch-validate-input-files-content");

        const std::string shared_header = (scratch / "shared.h").string();
        std::vector<std::string> dependency_args{"-x", "c-header"};
        dependency_args.push_back("-std=" + generated->standard);
        dependency_args.insert(dependency_args.end(), pch_flags.begin(), pch_flags.end());
        dependency_args.emplace_back("-c");
        dependency_args.push_back(shared_header);
        if (auto extra = collect_embedded_headers(shared_header, dependency_args)) {
            append_headers(headers, std::move(*extra));
        }

        CacheKey pch_key;
        pch_key.field("embedded-pch-v4");
        pch_key.field(embedded_toolchain_identity());
        pch_key.field(generated->standard);
        pch_key.field(arguments.target);
        pch_key.field(arguments.sysroot);
        for (const std::string& flag : pch_flags) {
            pch_key.field(flag);
        }
        for (const HeaderFile& header : headers) {
            pch_key.file(header.path, header.contents);
        }
        const std::string pch_key_value = pch_key.finish();
        std::string pch_source = shared_header;
        bool stable_header = false;
        if (cache) {
            const std::filesystem::path stable =
                cache->root() / "pch" / pch_key_value.substr(0, 2) / (pch_key_value + ".h");
            std::string existing;
            if (read_file(stable.string(), existing) && existing == generated->split.header) {
                pch_source = stable.string();
                stable_header = true;
            } else {
                std::error_code stable_error;
                std::filesystem::create_directories(stable.parent_path(), stable_error);
                if (!stable_error && write_file(stable.string(), generated->split.header)) {
                    pch_source = stable.string();
                    stable_header = true;
                }
            }
        }

        bool pch_ready = false;
        if (cache && stable_header) {
            if (const std::optional<std::string> stored = cache->load_pch(pch_key_value)) {
                pch_ready = write_file(pch_path, *stored);
            }
        }
        if (!pch_ready) {
            const mosaic::toolchain::CompileResult pch = mosaic::toolchain::compile_pch(
                pch_source,
                pch_path,
                generated->standard,
                pch_flags
            );
            if (!pch.ok) {
                std::cerr << pch.diagnostics;
                std::cerr << "error: the embedded C compiler failed to build the shared header\n";
                std::filesystem::remove_all(scratch, error);
                return exit_failure;
            }
            if (cache) {
                std::string pch_bytes;
                if (read_file(pch_path, pch_bytes)) {
                    static_cast<void>(cache->store_pch(pch_key_value, pch_bytes));
                }
            }
        }
        pch_finished = std::chrono::steady_clock::now();
        pch_ms = elapsed_ms(pch_started, pch_finished);
    }

    flags.push_back("-I" + scratch.string());
    if (embedded_compiler) {
        flags.push_back("-include-pch");
        flags.push_back(pch_path);
    }

    std::vector<std::string> key_flags = arguments.flags;
    if (pthread_flag) {
        key_flags.emplace_back("-pthread");
    }
    if (arguments.shared) {
        key_flags.emplace_back("-fPIC");
    }
    if (arguments.debug) {
        key_flags.emplace_back("-O0");
        key_flags.emplace_back("-g");
    }
    append_unique(key_flags, compile_options);

    const std::vector<TranslationUnit> translation_units =
        split_translation_units(*generated, arguments.c_units, arguments.c_batch_size);
    std::vector<std::string> objects;
    objects.reserve(translation_units.size());

    std::size_t function_total = 0;
    std::size_t function_rebuilt = 0;
    std::size_t function_reused = 0;

    const auto module_key_for = [&](std::string_view module) -> const ModuleCacheKey* {
        for (const ModuleCacheKey& key : generated->module_keys) {
            if (key.module_path == module) {
                return &key;
            }
        }
        return nullptr;
    };

    const auto compile_unit = [&](const std::string& input,
                                  const std::vector<std::string>& unit_flags,
                                  const std::string& unit_standard,
                                  const std::string& output) -> int {
        if (!embedded_compiler) {
            return run_process(
                object_command(*compiler, input, output, unit_standard, unit_flags, arguments.debug)
            );
        }

        std::vector<std::string> compile_args;
        compile_args.push_back("-std=" + unit_standard);
        if (arguments.debug) {
            compile_args.emplace_back("-O0");
            compile_args.emplace_back("-g");
        } else {
            compile_args.emplace_back("-O2");
        }
        compile_args.insert(compile_args.end(), unit_flags.begin(), unit_flags.end());
        compile_args.emplace_back("-fpch-validate-input-files-content");
        compile_args.emplace_back("-c");
        compile_args.push_back(input);
        compile_args.emplace_back("-o");
        compile_args.push_back(output);
        const mosaic::toolchain::CompileResult compiled = mosaic::toolchain::compile(compile_args);
        if (!compiled.ok) {
            std::cerr << compiled.diagnostics;
            return 1;
        }
        return 0;
    };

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
            result = compile_unit(source.string(), flags, generated->standard, object);
            if (result != 0) {
                break;
            }
            objects.push_back(object);
            continue;
        }

        const ModuleCacheKey* module_key = module_key_for(unit.module);
        std::string module_path;
        std::string module_interface;
        std::vector<std::string> dependency_interfaces;
        if (module_key != nullptr) {
            module_path = module_key->module_path;
            module_interface = module_key->interface_hash;
            dependency_interfaces = module_key->dependency_interfaces;
        }

        const std::string key = object_key(
            ObjectKey{
                .compiler = embedded_compiler ? embedded_identity : *compiler,
                .flags = key_flags,
                .standard = generated->standard,
                .defines = generated->defines,
                .include_dirs = generated->include_dirs,
                .target = arguments.target,
                .sysroot = arguments.sysroot,
                .source_path = unit.name,
                .source_contents = std::string(unit.text),
                .headers = headers,
                .contracts = generated->contracts,
                .debug = arguments.debug,
                .module_path = std::move(module_path),
                .module_interface_hash = std::move(module_interface),
                .dependency_interfaces = std::move(dependency_interfaces),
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
            result = compile_unit(source.string(), flags, generated->standard, object);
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
                result = compile_unit(input, unit_flags, unit.standard, object);
                if (result != 0) {
                    break;
                }
                objects.push_back(object);
                continue;
            }

            std::string contents;
            std::vector<HeaderFile> unit_headers;
            if (read_file(input, contents)) {
                if (embedded_compiler) {
                    std::vector<std::string> dependency_args;
                    dependency_args.push_back("-std=" + unit.standard);
                    if (arguments.debug) {
                        dependency_args.emplace_back("-O0");
                        dependency_args.emplace_back("-g");
                    } else {
                        dependency_args.emplace_back("-O2");
                    }
                    dependency_args
                        .insert(dependency_args.end(), unit_flags.begin(), unit_flags.end());
                    dependency_args.emplace_back("-c");
                    dependency_args.push_back(input);
                    if (auto collected = collect_embedded_headers(input, dependency_args)) {
                        unit_headers = std::move(*collected);
                    }
                } else if (
                    auto collected = header_dependencies(
                        *compiler,
                        unit_flags,
                        unit.standard,
                        input,
                        arguments.debug
                    )
                ) {
                    unit_headers = std::move(*collected);
                }
            }

            const std::string key = object_key(
                ObjectKey{
                    .compiler = embedded_compiler ? embedded_identity : *compiler,
                    .flags = unit_key_flags,
                    .standard = unit.standard,
                    .defines = unit.defines,
                    .include_dirs = unit.include_dirs,
                    .target = arguments.target,
                    .sysroot = arguments.sysroot,
                    .source_path = input,
                    .source_contents = std::move(contents),
                    .headers = std::move(unit_headers),
                    .contracts = generated->contracts,
                    .debug = arguments.debug,
                    .module_path = {},
                    .module_interface_hash = {},
                    .dependency_interfaces = {},
                }
            );

            const ObjectLookup lookup = load_object(*cache, key, object);
            if (lookup == ObjectLookup::Failed) {
                std::cerr << "error: cannot write " << object << '\n';
                result = exit_failure;
                break;
            }
            if (lookup == ObjectLookup::Miss) {
                result = compile_unit(input, unit_flags, unit.standard, object);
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
        if (pthread_flag) {
            link_flags.emplace_back("-pthread");
        }
        link_flags.insert(link_flags.end(), link_options.begin(), link_options.end());
        if (arguments.debug) {
            link_flags.emplace_back("-g");
        }
        if (arguments.shared) {
            link_flags.emplace_back("-shared");
            link_flags.emplace_back("-fPIC");
        }
        append_unique(link_flags, unit_link_options);
        if (embedded_compiler) {
            const std::string normalized_target = target ? target->clang_triple() : std::string{};
            const mosaic::toolchain::LinkResult linked = mosaic::toolchain::link(
                mosaic::toolchain::LinkRequest{
                    .output = executable,
                    .objects = objects,
                    .flags = link_flags,
                    .target = normalized_target,
                    .sysroot = resolve_sysroot(arguments.target, arguments.sysroot),
                }
            );
            if (!linked.ok) {
                std::cerr << linked.diagnostics;
                result = exit_failure;
            }
        } else {
            result = run_process(link_command(*compiler, objects, executable, link_flags));
        }
    }

    const auto linked_at = std::chrono::steady_clock::now();

    if (arguments.timings) {
        std::cerr << "timings:\n"
                  << "  generate-c: " << elapsed_ms(started, generated_at) << " ms\n"
                  << "  pch: " << pch_ms << " ms\n"
                  << "  compile: " << elapsed_ms(pch_finished, compiled_at) << " ms\n"
                  << "  link: " << elapsed_ms(compiled_at, linked_at) << " ms\n"
                  << "  total: " << elapsed_ms(started, linked_at) << " ms\n"
                  << "  modules: " << generated->split.modules.size() << " total, "
                  << generated->summary_cached << " cached, " << generated->summary_parsed
                  << " parsed, " << generated->module_keys.size() << " keys\n"
                  << "  generated-modules: " << generated->split.modules.size() << " total, "
                  << generated->modules_reused << " reused, " << generated->modules_rebuilt
                  << " rebuilt\n"
                  << "  generated-functions: " << generated->split.functions.size() << " total, "
                  << generated->functions_reused << " reused, " << generated->functions_rebuilt
                  << " rebuilt\n"
                  << "  meta-reused: " << generated->meta_reused << "\n"
                  << "  c-units: " << translation_units.size() << "\n"
                  << "  functions: " << function_total << " total, " << function_reused
                  << " reused, " << function_rebuilt << " rebuilt\n";
        if (generated->summary_corrupt != 0) {
            std::cerr << "  summary-corrupt: " << generated->summary_corrupt << "\n";
        }
    }

    if (result != 0) {
        std::cerr << "error: the C compiler failed\n";
        result = exit_failure;
    } else if ((arguments.via_c || arguments.tests) && arguments.run_output) {
        result = run_process({executable});
    }

    std::filesystem::remove_all(scratch, error);
    if (cache) {
        cache->trim();
    }
    return result;
}

}
