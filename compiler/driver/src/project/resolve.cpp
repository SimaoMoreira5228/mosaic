#include "project/resolve.hpp"

#include <algorithm>
#include <format>
#include <set>
#include <system_error>

#include "project/manifest.hpp"

namespace mosaic::driver {

namespace {

std::optional<std::filesystem::path> find_manifest(const std::filesystem::path& start) {
    std::error_code error;
    std::filesystem::path current = std::filesystem::absolute(start, error);
    if (error) {
        return std::nullopt;
    }

    if (std::filesystem::is_regular_file(current, error)) {
        current = current.parent_path();
    }

    while (!current.empty()) {
        std::filesystem::path candidate = current / "mosaic.toml";
        if (std::filesystem::is_regular_file(candidate, error)) {
            return candidate;
        }

        const std::filesystem::path parent = current.parent_path();
        if (parent == current) {
            break;
        }
        current = parent;
    }
    return std::nullopt;
}

void add_source(
    const std::filesystem::path& path,
    std::set<std::string>& seen,
    std::vector<std::string>& sources
) {
    std::error_code error;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(path, error);
    const std::string key = (error ? path : canonical).string();
    if (!seen.insert(key).second) {
        return;
    }
    sources.push_back(key);
}

bool collect_sources(
    const Manifest& manifest,
    std::set<std::string>& seen,
    std::vector<std::string>& sources,
    std::string& error
) {
    for (const std::string& entry : manifest.sources) {
        const std::filesystem::path path = manifest.root / entry;
        std::error_code fs_error;

        if (std::filesystem::is_regular_file(path, fs_error)) {
            add_source(path, seen, sources);
            continue;
        }
        if (!std::filesystem::is_directory(path, fs_error)) {
            error =
                std::format("{}: source path `{}` does not exist", manifest.root.string(), entry);
            return false;
        }

        std::vector<std::string> found;
        for (auto iterator = std::filesystem::recursive_directory_iterator(
                 path,
                 std::filesystem::directory_options::skip_permission_denied,
                 fs_error
             );
             iterator != std::filesystem::recursive_directory_iterator();
             ++iterator) {
            if (iterator->is_directory(fs_error)) {
                const std::string name = iterator->path().filename().string();
                if (name == ".git" || name == "build" || name == "target") {
                    iterator.disable_recursion_pending();
                }
                continue;
            }
            if (iterator->is_regular_file(fs_error) && iterator->path().extension() == ".mos") {
                found.push_back(iterator->path().string());
            }
        }

        std::ranges::sort(found);
        for (const std::string& file : found) {
            add_source(file, seen, sources);
        }
    }
    return true;
}

bool collect_package(
    const std::filesystem::path& manifest_path,
    std::set<std::string>& visited,
    std::set<std::string>& seen_sources,
    std::vector<std::string>& sources,
    std::string& error,
    Manifest* root_manifest,
    bool is_root
) {
    std::error_code fs_error;
    const std::filesystem::path canonical =
        std::filesystem::weakly_canonical(manifest_path, fs_error);
    const std::string key = (fs_error ? manifest_path : canonical).string();
    if (!visited.insert(key).second) {
        return true;
    }

    std::string manifest_error;
    const std::optional<Manifest> manifest = load_manifest(manifest_path, manifest_error);
    if (!manifest) {
        error = std::format("{}: {}", manifest_path.string(), manifest_error);
        return false;
    }

    if (is_root) {
        *root_manifest = *manifest;
    }

    if (!collect_sources(*manifest, seen_sources, sources, error)) {
        return false;
    }

    for (const Dependency& dependency : manifest->dependencies) {
        if (!dependency.path) {
            error = std::format(
                "{}: git dependency `{}` is not supported yet",
                manifest_path.string(),
                dependency.name
            );
            return false;
        }

        std::error_code path_error;
        const std::filesystem::path root =
            std::filesystem::weakly_canonical(manifest->root / *dependency.path, path_error);
        if (path_error) {
            error = std::format(
                "{}: dependency `{}` has an invalid path `{}`",
                manifest_path.string(),
                dependency.name,
                *dependency.path
            );
            return false;
        }

        const std::filesystem::path child = root / "mosaic.toml";
        if (!std::filesystem::is_regular_file(child, path_error)) {
            error = std::format(
                "{}: dependency `{}` has no mosaic.toml at {}",
                manifest_path.string(),
                dependency.name,
                root.string()
            );
            return false;
        }

        if (!collect_package(child, visited, seen_sources, sources, error, root_manifest, false)) {
            return false;
        }
    }
    return true;
}

}

std::optional<Project> resolve_manifest(const std::filesystem::path& manifest, std::string& error) {
    std::set<std::string> visited;
    std::set<std::string> seen_sources;
    std::vector<std::string> sources;
    Manifest root;

    if (!collect_package(manifest, visited, seen_sources, sources, error, &root, true)) {
        return std::nullopt;
    }

    return Project{
        .name = std::move(root.name),
        .root = std::move(root.root),
        .sources = std::move(sources),
    };
}

std::optional<Project> resolve_project(const std::filesystem::path& start, std::string& error) {
    const std::optional<std::filesystem::path> manifest = find_manifest(start);
    if (!manifest) {
        error = std::format("no mosaic.toml found from {}", start.string());
        return std::nullopt;
    }
    return resolve_manifest(*manifest, error);
}

}
