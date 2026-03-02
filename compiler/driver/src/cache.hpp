#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "project/digest.hpp"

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

    [[nodiscard]] const std::filesystem::path& root() const {
        return root_;
    }

  private:
    explicit DriverCache(std::filesystem::path root) : root_(std::move(root)) {
    }

    [[nodiscard]] std::filesystem::path entry_path(std::string_view key) const;

    std::filesystem::path root_;
};

std::string generated_c_key(const Compilation& compilation, bool library);

}
