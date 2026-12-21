#include "build/cache.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <span>
#include <string>
#include <string_view>

#include "build/build_identity.hpp"
#include "build/compiler.hpp"
#include "build/module_summary.hpp"
#include "build/type_hash.hpp"
#include "c/import/c_imports.hpp"
#include "run/pipeline.hpp"
#include "run/source_io.hpp"

#if !defined(MOSAIC_VERSION)
#define MOSAIC_VERSION "unknown"
#endif

namespace mosaic::driver {

namespace {

constexpr std::uint64_t cache_format_version = 22;

constexpr std::string_view compiler_version = MOSAIC_VERSION;

constexpr std::uint64_t default_max_bytes = 2ULL * 1024ULL * 1024ULL * 1024ULL;

std::uint64_t parse_size(std::string_view text, std::uint64_t fallback) {
    if (text.empty()) {
        return fallback;
    }

    std::uint64_t value = 0;
    std::size_t index = 0;
    while (index < text.size() && text[index] >= '0' && text[index] <= '9') {
        value = value * 10 + static_cast<std::uint64_t>(text[index] - '0');
        ++index;
    }
    if (index == 0) {
        return fallback;
    }

    std::uint64_t scale = 1;
    switch (text[index]) {
    case 'k':
    case 'K':
        scale = 1024;
        break;
    case 'm':
    case 'M':
        scale = 1024ULL * 1024ULL;
        break;
    case 'g':
    case 'G':
        scale = 1024ULL * 1024ULL * 1024ULL;
        break;
    default:
        break;
    }
    return value * scale;
}

void add_length(Sha256& hash, std::size_t length) {
    std::array<std::byte, 8> size{};
    for (std::size_t i = 0; i < 8; ++i) {
        size[7 - i] = static_cast<std::byte>((length >> (i * 8U)) & 0xffU);
    }
    hash.update(size);
}

std::string_view env_value(const char* name) {
    const char* value = std::getenv(name);
    if (value == nullptr) {
        return {};
    }
    return value;
}

}

void CacheKey::field(std::string_view value) {
    add_length(hash_, value.size());
    hash_.update(std::as_bytes(std::span(value)));
}

void CacheKey::file(std::string_view path, std::string_view contents) {
    field(path);
    field(contents);
}

std::string CacheKey::finish() {
    return hash_.finish();
}

std::optional<DriverCache> DriverCache::open() {
    const std::string_view override = env_value("MOSAIC_CACHE");
    if (!override.empty()) {
        if (override == "off") {
            return std::nullopt;
        }
        const std::uint64_t maximum = parse_size(env_value("MOSAIC_CACHE_MAX"), default_max_bytes);
        return DriverCache(std::filesystem::path(override), maximum);
    }

    const std::string_view xdg = env_value("XDG_CACHE_HOME");
    if (!xdg.empty()) {
        const std::uint64_t maximum = parse_size(env_value("MOSAIC_CACHE_MAX"), default_max_bytes);
        return DriverCache(std::filesystem::path(xdg) / "mosaic", maximum);
    }

    std::string_view home = env_value("HOME");
#ifdef _WIN32
    if (home.empty()) {
        home = env_value("USERPROFILE");
    }
#endif
    if (home.empty()) {
        return std::nullopt;
    }
    const std::uint64_t maximum = parse_size(env_value("MOSAIC_CACHE_MAX"), default_max_bytes);
    return DriverCache(std::filesystem::path(home) / ".cache" / "mosaic", maximum);
}

std::filesystem::path DriverCache::entry_path(std::string_view key) const {
    return root_ / "gen-c" / std::string(key.substr(0, 2)) / (std::string(key) + ".c");
}

std::filesystem::path DriverCache::object_path(std::string_view key) const {
    return root_ / "obj" / std::string(key.substr(0, 2)) / (std::string(key) + ".o");
}

std::filesystem::path DriverCache::pch_path(std::string_view key) const {
    return root_ / "pch" / std::string(key.substr(0, 2)) / (std::string(key) + ".pch");
}

std::filesystem::path DriverCache::summary_path(std::string_view key) const {
    return root_ / "summaries" / std::string(key.substr(0, 2)) / (std::string(key) + ".sum");
}

std::filesystem::path DriverCache::split_unit_path(std::string_view key) const {
    return root_ / "split" / std::string(key.substr(0, 2)) / (std::string(key) + ".c");
}

namespace {

std::optional<std::string> read_entry(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return std::nullopt;
    }

    std::string text;
    text.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    if (stream.bad()) {
        return std::nullopt;
    }
    return text;
}

bool write_entry(const std::filesystem::path& path, std::string_view key, std::string_view text) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) {
        return false;
    }

    std::random_device entropy;
    const std::filesystem::path temporary =
        path.parent_path() / (std::string(key) + "." + std::to_string(entropy()) + ".tmp");

    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        if (!stream) {
            return false;
        }
        stream.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!stream) {
            std::filesystem::remove(temporary, error);
            return false;
        }
    }

    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::filesystem::remove(path, error);
        std::filesystem::rename(temporary, path, error);
    }
    if (error) {
        std::filesystem::remove(temporary, error);
        return false;
    }
    return true;
}

}

namespace {

std::optional<std::string> read_cached(const std::filesystem::path& path) {
    std::optional<std::string> text = read_entry(path);
    if (text) {
        std::error_code error;
        std::filesystem::last_write_time(
            path,
            std::filesystem::file_time_type::clock::now(),
            error
        );
    }
    return text;
}

}

std::optional<std::string> DriverCache::load(std::string_view key) const {
    if (key.size() < 2) {
        return std::nullopt;
    }
    return read_cached(entry_path(key));
}

bool DriverCache::store(std::string_view key, std::string_view text) const {
    if (key.size() < 2) {
        return false;
    }
    return write_entry(entry_path(key), key, text);
}

std::optional<std::string> DriverCache::load_object(std::string_view key) const {
    if (key.size() < 2) {
        return std::nullopt;
    }
    return read_cached(object_path(key));
}

bool DriverCache::store_object(std::string_view key, std::string_view bytes) const {
    if (key.size() < 2) {
        return false;
    }
    return write_entry(object_path(key), key, bytes);
}

std::optional<std::string> DriverCache::load_pch(std::string_view key) const {
    if (key.size() < 2) {
        return std::nullopt;
    }
    return read_cached(pch_path(key));
}

bool DriverCache::store_pch(std::string_view key, std::string_view bytes) const {
    if (key.size() < 2) {
        return false;
    }
    return write_entry(pch_path(key), key, bytes);
}

std::optional<std::string> DriverCache::load_summary(std::string_view key) const {
    if (key.size() < 2) {
        return std::nullopt;
    }
    return read_cached(summary_path(key));
}

bool DriverCache::store_summary(std::string_view key, std::string_view bytes) const {
    if (key.size() < 2) {
        return false;
    }
    return write_entry(summary_path(key), key, bytes);
}

bool DriverCache::remove_summary(std::string_view key) const {
    if (key.size() < 2) {
        return false;
    }
    std::error_code error;
    return std::filesystem::remove(summary_path(key), error);
}

std::optional<std::string> DriverCache::load_split_unit(std::string_view key) const {
    if (key.size() < 2) {
        return std::nullopt;
    }
    return read_cached(split_unit_path(key));
}

bool DriverCache::store_split_unit(std::string_view key, std::string_view text) const {
    if (key.size() < 2) {
        return false;
    }
    return write_entry(split_unit_path(key), key, text);
}

void DriverCache::trim() const {
    collect();
}

void DriverCache::collect() const {
    if (max_bytes_ == 0) {
        return;
    }

    std::error_code error;
    const std::filesystem::path marker = root_ / ".last-collect";
    const bool explicit_max = !env_value("MOSAIC_CACHE_MAX").empty();
    if (!explicit_max) {
        const auto last = std::filesystem::last_write_time(marker, error);
        if (!error) {
            const auto age = std::filesystem::file_time_type::clock::now() - last;
            if (age < std::chrono::minutes(1)) {
                return;
            }
        }
    }

    const auto touch_marker = [&](std::filesystem::file_time_type now) {
        std::filesystem::create_directories(root_, error);
        std::ofstream stream(marker, std::ios::binary | std::ios::trunc);
        if (stream) {
            stream << "collect\n";
        }
        std::filesystem::last_write_time(marker, now, error);
    };

    struct Entry {
        std::filesystem::path path;
        std::uint64_t size = 0;
        std::filesystem::file_time_type written;
    };

    std::vector<Entry> entries;
    std::uint64_t total = 0;

    for (const std::filesystem::path& root :
         {root_ / "gen-c", root_ / "obj", root_ / "pch", root_ / "summaries", root_ / "split"}) {
        for (auto iterator = std::filesystem::recursive_directory_iterator(
                 root,
                 std::filesystem::directory_options::skip_permission_denied,
                 error
             );
             iterator != std::filesystem::recursive_directory_iterator();
             ++iterator) {
            if (!iterator->is_regular_file(error)) {
                continue;
            }
            const std::uintmax_t size = iterator->file_size(error);
            if (error) {
                continue;
            }
            const std::filesystem::file_time_type written =
                std::filesystem::last_write_time(iterator->path(), error);
            entries.push_back(
                Entry{
                    .path = iterator->path(),
                    .size = static_cast<std::uint64_t>(size),
                    .written = written,
                }
            );
            total += static_cast<std::uint64_t>(size);
        }
    }

    const auto now = std::filesystem::file_time_type::clock::now();
    if (total <= max_bytes_) {
        touch_marker(now);
        return;
    }

    std::ranges::sort(entries, [](const Entry& left, const Entry& right) {
        return left.written < right.written;
    });

    const std::uint64_t target = max_bytes_ - max_bytes_ / 10;
    for (const Entry& entry : entries) {
        if (total <= target) {
            break;
        }
        std::filesystem::remove(entry.path, error);
        if (!error) {
            total = total > entry.size ? total - entry.size : 0;
        }
    }

    touch_marker(now);
}

void add_compilation_context(
    CacheKey& key,
    const Compilation& compilation,
    bool library,
    bool split,
    bool tests,
    bool debug,
    cgen::CProfile profile
) {
    const SourceSet& set = compilation.set;
    key.field(std::to_string(cache_format_version));
    key.field(compiler_version);
    key.field(compiler_build_identity());
    key.field(embedded_toolchain_identity());
    key.field(compilation.summary_context.hash);
    key.field(library ? "library" : "executable");
    key.field(split ? "split" : "whole");
    key.field(tests ? "tests" : "program");
    key.field(debug ? "debug" : "optimized");
    key.field(profile == cgen::CProfile::Extensions ? "extensions" : "portable");
    key.field(set.standard);
    key.field(set.profile);
    key.field(set.edition);
    key.field(set.target);
    key.field(set.sysroot);

    key.field(std::to_string(set.defines.size()));
    for (const std::string& define : set.defines) {
        key.field(define);
    }

    key.field(std::to_string(set.include_dirs.size()));
    for (const std::string& directory : set.include_dirs) {
        key.field(directory);
    }

    key.field(std::to_string(set.includes.size()));
    for (const std::string& header : set.includes) {
        const std::string resolved = resolve_c_header(header, set.include_dirs);
        key.field(header);
        key.field(resolved);

        std::string contents;
        if (read_file(resolved, contents)) {
            key.field("contents");
            key.field(contents);
        } else {
            key.field("unavailable");
        }
    }

    key.field("contracts");
    key.field(std::to_string(compilation.contracts.contracts.size()));
    for (const c_contract::LoadedContract& loaded : compilation.contracts.contracts) {
        key.field(loaded.contract.name);
        key.field(c_contract::provenance_name(loaded.contract.provenance));
        key.field(loaded.hash);
    }

    for (const TypeLayoutHash& layout : layout_hashes(compilation)) {
        key.field("layout");
        key.field(layout.module);
        key.field(layout.type);
        key.field(layout.hash);
        key.field(layout.reloadable ? "reloadable" : "fixed");
    }
}

void add_summary_hashes(CacheKey& key, const Compilation& compilation) {
    if (compilation.module_summaries.empty()) {
        key.field("sources-raw");
        key.field(std::to_string(compilation.set.files.size()));
        for (const base::FileId id : compilation.set.files) {
            const base::SourceFile& source = compilation.sources.file(id);
            key.file(source.path(), source.text());
        }
        return;
    }

    key.field(std::to_string(compilation.module_summaries.size()));
    for (const ModuleSummary& summary : compilation.module_summaries) {
        key.field(summary.module_path);
        key.field(summary.source_path);
        key.field(summary.semantic_hash);
        key.field(summary.line_hash);
        key.field(summary.interface_hash);
        key.field(summary.codegen_hash);
        key.field(std::to_string(summary.meta_dependencies.size()));
        for (const std::string& dependency : summary.meta_dependencies) {
            key.field(dependency);
        }
    }
}

std::string module_scope_material(const Compilation& compilation) {
    CacheKey key;
    key.field(std::to_string(cache_format_version));
    key.field(compiler_version);
    key.field(compiler_build_identity());
    key.field(embedded_toolchain_identity());
    key.field(compilation.summary_context.hash);
    for (const ModuleSummary& summary : compilation.module_summaries) {
        key.field(summary.module_path);
        key.field(summary.interface_hash);
    }
    return key.finish();
}

std::string generated_c_key(
    const Compilation& compilation,
    bool library,
    bool split,
    bool tests,
    bool debug,
    cgen::CProfile profile
) {
    CacheKey key;
    add_compilation_context(key, compilation, library, split, tests, debug, profile);
    add_summary_hashes(key, compilation);
    return key.finish();
}

std::vector<ModuleCacheKey> module_cache_keys(
    const Compilation& compilation,
    bool library,
    bool split,
    bool tests,
    bool debug,
    cgen::CProfile profile
) {
    const std::string scope = module_scope_material(compilation);

    std::vector<ModuleCacheKey> keys;
    keys.reserve(compilation.module_summaries.size());
    for (const ModuleSummary& summary : compilation.module_summaries) {
        CacheKey key;
        key.field("module-c");
        key.field(std::to_string(cache_format_version));
        key.field(compiler_version);
        key.field(compiler_build_identity());
        key.field(embedded_toolchain_identity());
        key.field(compilation.summary_context.hash);
        key.field(library ? "library" : "executable");
        key.field(split ? "split" : "whole");
        key.field(tests ? "tests" : "program");
        key.field(debug ? "debug" : "optimized");
        key.field(profile == cgen::CProfile::Extensions ? "extensions" : "portable");
        key.field(compilation.set.standard);
        key.field(compilation.set.profile);
        key.field(compilation.set.edition);
        key.field(compilation.set.target);
        key.field(compilation.set.sysroot);
        key.field(scope);
        key.field(summary.module_path);
        key.field(summary.source_path);
        key.field(summary.semantic_hash);
        key.field(summary.line_hash);
        key.field(summary.interface_hash);
        key.field(summary.codegen_hash);
        key.field(std::to_string(summary.meta_dependencies.size()));
        for (const std::string& dependency : summary.meta_dependencies) {
            key.field(dependency);
        }
        std::vector<std::string> dependencies = direct_import_codegen_hashes(compilation, summary);
        key.field(std::to_string(dependencies.size()));
        for (const std::string& dependency : dependencies) {
            key.field(dependency);
        }

        keys.push_back(
            ModuleCacheKey{
                .module_path = summary.module_path,
                .interface_hash = summary.interface_hash,
                .codegen_hash = summary.codegen_hash,
                .dependency_interfaces = direct_import_interface_hashes(compilation, summary),
                .action_key = key.finish(),
            }
        );
    }
    return keys;
}

std::string split_unit_key(const ModuleCacheKey& module, std::string_view unit_path) {
    CacheKey key;
    key.field("split-unit");
    key.field(module.action_key);
    key.field(unit_path);
    return key.finish();
}

namespace {

void add_strings(CacheKey& key, const std::vector<std::string>& values) {
    key.field(std::to_string(values.size()));
    for (const std::string& value : values) {
        key.field(value);
    }
}

std::string join_make_lines(std::string_view text) {
    std::string joined;
    joined.reserve(text.size());

    for (std::size_t index = 0; index < text.size(); ++index) {
        if (text[index] == '\\') {
            if (index + 1 < text.size() && text[index + 1] == '\n') {
                ++index;
                joined.push_back(' ');
                continue;
            }
            if (index + 2 < text.size() && text[index + 1] == '\r' && text[index + 2] == '\n') {
                index += 2;
                joined.push_back(' ');
                continue;
            }
        }
        joined.push_back(text[index]);
    }
    return joined;
}

std::vector<std::string> split_dependencies(std::string_view text) {
    std::vector<std::string> paths;
    std::string current;

    const auto flush = [&]() {
        if (!current.empty()) {
            paths.push_back(std::move(current));
            current.clear();
        }
    };

    for (std::size_t index = 0; index < text.size(); ++index) {
        const char character = text[index];
        if (character == '\\' && index + 1 < text.size()) {
            current.push_back(text[++index]);
            continue;
        }
        if (character == ' ' || character == '\t' || character == '\n' || character == '\r') {
            flush();
            continue;
        }
        current.push_back(character);
    }
    flush();
    return paths;
}

std::optional<std::vector<std::string>> make_dependencies(std::string_view output) {
    const std::string joined = join_make_lines(output);

    std::size_t colon = std::string::npos;
    for (std::size_t index = 0; index < joined.size(); ++index) {
        if (joined[index] != ':') {
            continue;
        }
        const bool separated = index + 1 == joined.size() || joined[index + 1] == ' ' ||
            joined[index + 1] == '\t' || joined[index + 1] == '\n' || joined[index + 1] == '\r';
        if (separated) {
            colon = index;
            break;
        }
    }
    if (colon == std::string::npos) {
        return std::nullopt;
    }
    return split_dependencies(std::string_view(joined).substr(colon + 1));
}

}

std::optional<std::vector<HeaderFile>> header_dependencies(
    const std::vector<std::string>& compiler,
    const std::vector<std::string>& flags,
    const std::string& standard,
    const std::string& source,
    bool debug
) {
    const std::optional<std::string> output =
        capture_process(dependency_command(compiler, source, standard, flags, debug));
    if (!output) {
        return std::nullopt;
    }

    std::optional<std::vector<std::string>> printed = make_dependencies(*output);
    if (!printed) {
        return std::nullopt;
    }

    std::erase(*printed, source);
    std::ranges::sort(*printed);
    const auto unique = std::ranges::unique(*printed);
    printed->erase(unique.begin(), unique.end());

    std::vector<HeaderFile> headers;
    headers.reserve(printed->size());
    for (const std::string& path : *printed) {
        std::string contents;
        if (!read_file(path, contents)) {
            return std::nullopt;
        }
        headers.push_back(HeaderFile{.path = path, .contents = std::move(contents)});
    }
    return headers;
}

std::string object_key(const ObjectKey& inputs) {
    CacheKey key;
    key.field("object");
    key.field(std::to_string(cache_format_version));
    key.field(inputs.standard);
    key.field(inputs.target);
    key.field(inputs.sysroot);
    key.field(inputs.debug ? "debug" : "optimized");
    key.field(inputs.module_path);
    key.field(inputs.module_interface_hash);
    key.field(std::to_string(inputs.dependency_interfaces.size()));
    for (const std::string& dependency : inputs.dependency_interfaces) {
        key.field(dependency);
    }
    add_strings(key, inputs.compiler);
    add_strings(key, inputs.flags);
    add_strings(key, inputs.defines);
    add_strings(key, inputs.include_dirs);
    add_strings(key, inputs.contracts);
    key.file(inputs.source_path, inputs.source_contents);
    key.field(std::to_string(inputs.headers.size()));
    for (const HeaderFile& header : inputs.headers) {
        key.file(header.path, header.contents);
    }
    return key.finish();
}

}
