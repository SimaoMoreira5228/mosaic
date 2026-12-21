#pragma once

#include <filesystem>
#include <map>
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

struct CLibrary {
    std::string name;
    std::vector<std::string> headers;
    std::vector<std::string> sources;
    std::vector<std::string> include_dirs;
    std::vector<std::string> defines;
    std::vector<std::string> flags;
    std::vector<std::string> link_flags;
    std::map<std::string, std::vector<std::string>> target_link_flags;
    std::string standard = "c11";
};

struct Manifest {
    std::filesystem::path root;
    std::string name;
    std::string version = "0.1.0";
    std::string edition = "2026";
    std::string profile = "std";
    std::vector<std::string> sources{"src"};
    std::vector<Dependency> dependencies;
    std::vector<Dependency> patches;
    std::vector<CLibrary> c_libraries;
};

std::optional<Manifest> load_manifest(const std::filesystem::path& path, std::string& error);

}
