#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace mosaic::driver {

struct Project {
    std::string name;
    std::filesystem::path root;
    std::vector<std::string> sources;
};

std::optional<Project> resolve_project(const std::filesystem::path& start, std::string& error);

std::optional<Project> current_project(std::string& error);

std::optional<Project> resolve_manifest(const std::filesystem::path& manifest, std::string& error);

std::optional<std::filesystem::path> find_project_manifest(const std::filesystem::path& start);

bool forget_lock_entry(
    const std::filesystem::path& manifest,
    const std::string& name,
    std::string& error
);

}
