#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace mosaic::driver {

struct Dependency {
    std::string name;
    std::optional<std::string> path;
    std::optional<std::string> git;
    std::optional<std::string> rev;
    std::optional<std::string> tag;
    std::optional<std::string> branch;
    std::optional<std::string> dir;
};

struct Manifest {
    std::filesystem::path root;
    std::string name;
    std::vector<std::string> sources{"src"};
    std::vector<Dependency> dependencies;
    std::vector<Dependency> patches;
};

std::optional<Manifest> load_manifest(const std::filesystem::path& path, std::string& error);

}
