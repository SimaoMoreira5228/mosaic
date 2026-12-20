#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "emit.hpp"
#include "project/package/digest.hpp"

namespace mosaic::driver {

struct Compilation;

class CacheKey {
  public:
    void field(std::string_view value);

    void file(std::string_view path, std::string_view contents);

    [[nodiscard]] std::string finish();

  private:
    Sha256 hash_;
};

class DriverCache {
  public:
    static std::optional<DriverCache> open();

    [[nodiscard]] std::optional<std::string> load(std::string_view key) const;

    bool store(std::string_view key, std::string_view text) const;

    [[nodiscard]] std::optional<std::string> load_object(std::string_view key) const;

    bool store_object(std::string_view key, std::string_view bytes) const;

    [[nodiscard]] std::optional<std::string> load_pch(std::string_view key) const;

    bool store_pch(std::string_view key, std::string_view bytes) const;

    [[nodiscard]] const std::filesystem::path& root() const {
        return root_;
    }

  private:
    explicit DriverCache(std::filesystem::path root, std::uint64_t max_bytes) :
        root_(std::move(root)), max_bytes_(max_bytes) {
    }

    void collect() const;

    [[nodiscard]] std::filesystem::path entry_path(std::string_view key) const;

    [[nodiscard]] std::filesystem::path object_path(std::string_view key) const;

    [[nodiscard]] std::filesystem::path pch_path(std::string_view key) const;

    std::filesystem::path root_;
    std::uint64_t max_bytes_ = 0;
};

std::string generated_c_key(
    const Compilation& compilation,
    bool library,
    bool split = false,
    bool tests = false,
    bool debug = false,
    cgen::CProfile profile = cgen::CProfile::Portable
);

struct HeaderFile {
    std::string path;
    std::string contents;
};

std::optional<std::vector<HeaderFile>> header_dependencies(
    const std::vector<std::string>& compiler,
    const std::vector<std::string>& flags,
    const std::string& standard,
    const std::string& source,
    bool debug = false
);

struct ObjectKey {
    std::vector<std::string> compiler;
    std::vector<std::string> flags;
    std::string standard;
    std::vector<std::string> defines;
    std::vector<std::string> include_dirs;
    std::string target;
    std::string sysroot;
    std::string source_path;
    std::string source_contents;
    std::vector<HeaderFile> headers;
    std::vector<std::string> contracts;
    bool debug = false;
};

std::string object_key(const ObjectKey& inputs);

}
