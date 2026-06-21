#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "project/package/manifest.hpp"

namespace mosaic::driver {

struct GitPackage {
    std::string commit;
    std::filesystem::path root;
};

std::string dependency_dir(const Dependency& dependency);

std::optional<GitPackage> fetch_git_package(
    const Dependency& dependency,
    const std::string& pinned_commit,
    std::string& error
);

}
