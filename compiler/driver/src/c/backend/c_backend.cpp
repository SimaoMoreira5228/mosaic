#include "c/backend/c_backend.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <limits>
#include <set>

#include "abi/abi.hpp"
#include "build/cache.hpp"
#include "build/compiler.hpp"
#include "build/type_hash.hpp"
#include "check.hpp"
#include "diagnostics/checkfree.hpp"
#include "emit.hpp"
#include "lower/lower.hpp"
#include "run/pipeline.hpp"
#include "run/source_io.hpp"

namespace mosaic::driver {

namespace {

std::vector<std::string> contract_identity(const Compilation& compilation) {
    std::vector<std::string> identity;
    identity.reserve(compilation.contracts.contracts.size());
    for (const c_contract::LoadedContract& loaded : compilation.contracts.contracts) {
        identity.push_back(
            std::format(
                "{}:{}:{}",
                loaded.contract.name,
                c_contract::provenance_name(loaded.contract.provenance),
                loaded.hash
            )
        );
    }
    return identity;
}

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
            compilation.sources,
            compilation.set.target
        );
    }

    if (!compilation.diagnostics.has_errors()) {
        static_cast<void>(own::check(mir, env, compilation.diagnostics, own::Options{}));
    }

    enforce_checkfree(mir, env, compilation.diagnostics);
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

void append_number(std::string& out, std::size_t value) {
    out += std::to_string(value);
    out += '\n';
}

void append_field(std::string& out, std::string_view value) {
    append_number(out, value.size());
    out += value;
}

bool take_number(std::string_view text, std::size_t& cursor, std::size_t& value) {
    const std::size_t start = cursor;
    std::size_t number = 0;
    while (cursor < text.size() && text[cursor] >= '0' && text[cursor] <= '9') {
        if (number > (std::numeric_limits<std::size_t>::max() - 9) / 10) {
            return false;
        }
        number = number * 10 + static_cast<std::size_t>(text[cursor] - '0');
        ++cursor;
    }
    if (cursor == start || cursor >= text.size() || text[cursor] != '\n') {
        return false;
    }
    ++cursor;
    value = number;
    return true;
}

bool take_field(std::string_view text, std::size_t& cursor, std::string& out) {
    std::size_t length = 0;
    if (!take_number(text, cursor, length)) {
        return false;
    }
    if (length > text.size() - cursor) {
        return false;
    }
    out.assign(text.substr(cursor, length));
    cursor += length;
    return true;
}

std::string serialize_split(const cgen::SplitC& split) {
    std::string out = "MSC3\n";
    append_field(out, split.header);
    append_field(out, split.shared);
    append_field(out, split.exports);
    append_number(out, split.modules.size());

    for (const cgen::ModuleC& module : split.modules) {
        append_field(out, module.path);
        append_field(out, module.module);
        append_field(out, module.text);
    }

    append_number(out, split.functions.size());
    for (const cgen::ModuleC& function : split.functions) {
        append_field(out, function.path);
        append_field(out, function.module);
        append_field(out, function.text);
    }
    return out;
}

bool deserialize_split(std::string_view text, cgen::SplitC& split) {
    if (!text.starts_with("MSC3\n")) {
        return false;
    }

    std::size_t cursor = 5;
    if (!take_field(text, cursor, split.header) || !take_field(text, cursor, split.shared) ||
        !take_field(text, cursor, split.exports)) {
        return false;
    }

    std::size_t count = 0;
    if (!take_number(text, cursor, count)) {
        return false;
    }

    split.modules.clear();
    split.modules.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        cgen::ModuleC module;
        if (!take_field(text, cursor, module.path) || !take_field(text, cursor, module.module) ||
            !take_field(text, cursor, module.text)) {
            return false;
        }
        split.modules.push_back(std::move(module));
    }

    std::size_t functions = 0;
    if (!take_number(text, cursor, functions)) {
        return false;
    }

    split.functions.clear();
    split.functions.reserve(functions);
    for (std::size_t index = 0; index < functions; ++index) {
        cgen::ModuleC function;
        if (!take_field(text, cursor, function.path) ||
            !take_field(text, cursor, function.module) ||
            !take_field(text, cursor, function.text)) {
            return false;
        }
        split.functions.push_back(std::move(function));
    }
    return cursor == text.size();
}

}

std::optional<GeneratedC> generate_c(
    const std::vector<std::string>& paths,
    bool library,
    std::string_view target,
    std::string_view sysroot,
    bool debug,
    cgen::CProfile profile,
    int jobs
) {
    Compilation compilation;
    compilation.target = std::string(target);
    compilation.sysroot = std::string(sysroot);
    compilation.jobs = jobs;

    if (!analyze(compilation, paths)) {
        return std::nullopt;
    }

    std::optional<DriverCache> cache;
    std::string key;
    if (!compilation.diagnostics.has_errors()) {
        cache = DriverCache::open();
        if (cache) {
            key = generated_c_key(compilation, library, false, false, debug, profile);
            if (std::optional<std::string> cached = cache->load(key)) {
                return GeneratedC{
                    .text = std::move(*cached),
                    .include_dirs = compilation.set.include_dirs,
                    .defines = compilation.set.defines,
                    .standard = compilation.set.standard,
                    .units = compilation.set.c_units,
                    .layouts = {},
                    .contracts = contract_identity(compilation),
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

    std::vector<TypeLayoutHash> layouts = layout_hashes(compilation);
    std::vector<cgen::TypeLayout> table;
    table.reserve(layouts.size());
    for (const TypeLayoutHash& layout : layouts) {
        table.push_back(
            cgen::TypeLayout{
                .module = layout.module,
                .type = layout.type,
                .hash = layout.hash,
                .reloadable = layout.reloadable,
            }
        );
    }

    std::string text;
    const cgen::Options options{
        .library = library,
        .includes = compilation.set.includes,
        .accessor_decls = compilation.set.c_accessor_decls,
        .accessors = compilation.set.c_accessors,
        .layouts = std::move(table),
        .profile = profile,
    };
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
        .layouts = std::move(layouts),
        .contracts = contract_identity(compilation),
    };
}

std::optional<GeneratedSplit> generate_c_modules(
    const std::vector<std::string>& paths,
    bool library,
    std::string_view target,
    std::string_view sysroot,
    bool tests,
    bool debug,
    cgen::CProfile profile,
    int jobs
) {
    Compilation compilation;
    compilation.target = std::string(target);
    compilation.sysroot = std::string(sysroot);
    compilation.jobs = jobs;

    if (!analyze(compilation, paths)) {
        return std::nullopt;
    }

    const auto fill_stats = [&](GeneratedSplit& result) {
        result.summary_cached = compilation.summary_stats.loaded;
        result.summary_parsed = compilation.summary_stats.parsed;
        result.summary_saved = compilation.summary_stats.saved;
        result.summary_corrupt = compilation.summary_stats.corrupt;
        result.meta_reused = compilation.summary_stats.meta_reused;
    };

    std::optional<DriverCache> cache;
    std::string key;
    cgen::SplitC split;
    const std::vector<TypeLayoutHash> layouts = layout_hashes(compilation);
    std::vector<ModuleCacheKey> module_keys;

    if (!compilation.diagnostics.has_errors()) {
        cache = DriverCache::open();
        module_keys = module_cache_keys(compilation, library, true, tests, debug, profile);
        if (cache) {
            key = generated_c_key(compilation, library, true, tests, debug, profile);
            if (std::optional<std::string> cached = cache->load(key)) {
                if (!deserialize_split(*cached, split)) {
                    split = {};
                }
            }
        }
    }

    const bool full_hit = !split.header.empty() || !split.shared.empty();
    if (!full_hit) {
        mir::Mir mir;
        if (!lower_and_check(compilation, mir)) {
            return std::nullopt;
        }

        const mir::Env env{
            .package = compilation.resolved.package,
            .typed = compilation.typed,
            .interner = compilation.interner,
        };

        cgen::SplitC emitted_split;
        std::vector<cgen::TypeLayout> table;
        table.reserve(layouts.size());
        for (const TypeLayoutHash& layout : layouts) {
            table.push_back(
                cgen::TypeLayout{
                    .module = layout.module,
                    .type = layout.type,
                    .hash = layout.hash,
                    .reloadable = layout.reloadable,
                }
            );
        }

        const cgen::Options options{
            .library = library,
            .includes = compilation.set.includes,
            .accessor_decls = compilation.set.c_accessor_decls,
            .accessors = compilation.set.c_accessors,
            .layouts = std::move(table),
            .profile = profile,
        };
        const auto emitted = tests
            ? cgen::emit_test_c_modules(mir, env, compilation.sources, options, emitted_split)
            : cgen::emit_c_modules(mir, env, compilation.sources, options, emitted_split);
        if (!emitted) {
            std::cerr << "error[" << emitted.error().code << "]: " << emitted.error().message
                      << '\n';
            return std::nullopt;
        }
        split = std::move(emitted_split);

        if (cache) {
            static_cast<void>(cache->store(key, serialize_split(split)));
        }
    }

    std::size_t modules_reused = 0;
    std::size_t modules_rebuilt = 0;
    std::size_t functions_reused = 0;
    std::size_t functions_rebuilt = 0;

    if (!full_hit && cache) {
        const auto key_for = [&](const std::string& module) -> const ModuleCacheKey* {
            for (const ModuleCacheKey& entry : module_keys) {
                if (entry.module_path == module) {
                    return &entry;
                }
            }
            return nullptr;
        };

        const auto sync_unit = [&](cgen::ModuleC& unit,
                                   std::string_view kind,
                                   std::size_t& reused,
                                   std::size_t& rebuilt) {
            const ModuleCacheKey* module_key = key_for(unit.module);
            if (module_key == nullptr) {
                ++rebuilt;
                return;
            }
            const std::string unit_key =
                split_unit_key(*module_key, std::string(kind) + ":" + unit.path);
            if (std::optional<std::string> cached = cache->load_split_unit(unit_key)) {
                if (*cached == unit.text) {
                    ++reused;
                    return;
                }
                ++rebuilt;
                static_cast<void>(cache->store_split_unit(unit_key, unit.text));
                return;
            }
            ++rebuilt;
            static_cast<void>(cache->store_split_unit(unit_key, unit.text));
        };

        for (cgen::ModuleC& module : split.modules) {
            sync_unit(module, "module", modules_reused, modules_rebuilt);
        }
        for (cgen::ModuleC& function : split.functions) {
            sync_unit(function, "function", functions_reused, functions_rebuilt);
        }
    } else if (full_hit) {
        modules_reused = split.modules.size();
        functions_reused = split.functions.size();
    }

    GeneratedSplit result{
        .split = std::move(split),
        .include_dirs = compilation.set.include_dirs,
        .defines = compilation.set.defines,
        .standard = compilation.set.standard,
        .includes = compilation.set.includes,
        .units = compilation.set.c_units,
        .layouts = layouts,
        .contracts = contract_identity(compilation),
        .module_keys = std::move(module_keys),
        .modules_reused = modules_reused,
        .modules_rebuilt = modules_rebuilt,
        .functions_reused = functions_reused,
        .functions_rebuilt = functions_rebuilt,
        .generated_cache_hit = full_hit,
    };
    fill_stats(result);
    return result;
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

    if (!write("shared.h", split.header) || !write("shared.c", split.shared)) {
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
            arguments.sysroot,
            false,
            arguments.debug,
            arguments.profile,
            arguments.jobs
        );
        if (!split) {
            return exit_failure;
        }
        return emit_split(split->split, arguments.split);
    }

    const auto generated = generate_c(
        arguments.paths,
        arguments.library,
        arguments.target,
        arguments.sysroot,
        arguments.debug,
        arguments.profile,
        arguments.jobs
    );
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
    compilation.jobs = arguments.jobs;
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
    const auto emitted = cgen::emit_header(mir, env, text, arguments.profile);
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

}
