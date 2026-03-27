#include "cache.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <span>
#include <string>
#include <string_view>

#include "c_imports.hpp"
#include "pipeline.hpp"
#include "source_io.hpp"

#if !defined(MOSAIC_VERSION)
#define MOSAIC_VERSION "unknown"
#endif

namespace mosaic::driver {

namespace {

constexpr std::uint64_t cache_format_version = 2;

constexpr std::string_view compiler_version = MOSAIC_VERSION;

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
        return DriverCache(std::filesystem::path(override));
    }

    const std::string_view xdg = env_value("XDG_CACHE_HOME");
    if (!xdg.empty()) {
        return DriverCache(std::filesystem::path(xdg) / "mosaic");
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
    return DriverCache(std::filesystem::path(home) / ".cache" / "mosaic");
}

std::filesystem::path DriverCache::entry_path(std::string_view key) const {
    return root_ / "gen-c" / std::string(key.substr(0, 2)) / (std::string(key) + ".c");
}

std::filesystem::path DriverCache::object_path(std::string_view key) const {
    return root_ / "obj" / std::string(key.substr(0, 2)) / (std::string(key) + ".o");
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

std::optional<std::string> DriverCache::load(std::string_view key) const {
    if (key.size() < 2) {
        return std::nullopt;
    }
    return read_entry(entry_path(key));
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
    return read_entry(object_path(key));
}

bool DriverCache::store_object(std::string_view key, std::string_view bytes) const {
    if (key.size() < 2) {
        return false;
    }
    return write_entry(object_path(key), key, bytes);
}

std::string generated_c_key(const Compilation& compilation, bool library) {
    const SourceSet& set = compilation.set;
    CacheKey key;
    key.field(std::to_string(cache_format_version));
    key.field(compiler_version);
    key.field(library ? "library" : "executable");
    key.field(set.standard);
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

    key.field(std::to_string(set.files.size()));
    for (const base::FileId id : set.files) {
        const base::SourceFile& source = compilation.sources.file(id);
        key.file(source.path(), source.text());
    }

    return key.finish();
}

namespace {

void add_strings(CacheKey& key, const std::vector<std::string>& values) {
    key.field(std::to_string(values.size()));
    for (const std::string& value : values) {
        key.field(value);
    }
}

}

std::string object_key(const ObjectKey& inputs) {
    CacheKey key;
    key.field("object");
    key.field(std::to_string(cache_format_version));
    key.field(inputs.standard);
    key.field(inputs.target);
    key.field(inputs.sysroot);
    add_strings(key, inputs.compiler);
    add_strings(key, inputs.flags);
    add_strings(key, inputs.defines);
    add_strings(key, inputs.include_dirs);
    key.file(inputs.source_path, inputs.source_contents);
    return key.finish();
}

}
