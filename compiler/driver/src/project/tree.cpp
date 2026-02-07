#include "project/tree.hpp"

#include <format>
#include <ostream>
#include <set>
#include <system_error>

#include "project/lock.hpp"
#include "project/manifest.hpp"
#include "project/resolve.hpp"

namespace mosaic::driver {

namespace {

std::string request_of(const Dependency& dependency) {
    if (dependency.rev) {
        return "rev " + *dependency.rev;
    }
    if (dependency.tag) {
        return "tag " + *dependency.tag;
    }
    if (dependency.branch) {
        return "branch " + *dependency.branch;
    }
    return "unpinned";
}

std::string label_of(const Dependency& dependency, const Lock& lock) {
    if (dependency.path) {
        return std::format("{} (path {})", dependency.name, *dependency.path);
    }
    if (!dependency.git) {
        return dependency.name;
    }

    std::string label =
        std::format("{} (git {} {}", dependency.name, *dependency.git, request_of(dependency));
    if (dependency.dir) {
        label += std::format(", dir {}", *dependency.dir);
    }
    label += ')';

    if (const LockEntry* entry = find_lock_entry(lock, dependency.name);
        entry != nullptr && entry->commit.size() >= 8) {
        label += std::format(" [{}]", entry->commit.substr(0, 8));
    }
    return label;
}

bool print_manifest(
    const std::filesystem::path& manifest_path,
    const std::string& prefix,
    const Lock& lock,
    std::set<std::string>& visited,
    std::ostream& out,
    std::string& error,
    bool root
) {
    std::error_code fs_error;
    const std::filesystem::path canonical =
        std::filesystem::weakly_canonical(manifest_path, fs_error);
    const std::string key = (fs_error ? manifest_path : canonical).string();

    const bool seen = !visited.insert(key).second;

    std::string manifest_error;
    const std::optional<Manifest> manifest = load_manifest(manifest_path, manifest_error);
    if (!manifest) {
        error = std::format("{}: {}", manifest_path.string(), manifest_error);
        return false;
    }

    if (root) {
        out << manifest->name << '\n';
    }

    for (std::size_t i = 0; i < manifest->dependencies.size(); ++i) {
        const Dependency& dependency = manifest->dependencies[i];
        const bool dependency_last = i + 1 == manifest->dependencies.size();

        out << prefix << (dependency_last ? "└── " : "├── ") << label_of(dependency, lock);
        if (seen) {
            out << " (already shown)";
        }
        out << '\n';

        if (seen || !dependency.path) {
            continue;
        }

        const std::filesystem::path child =
            std::filesystem::weakly_canonical(manifest->root / *dependency.path, fs_error);
        if (fs_error) {
            error = std::format(
                "{}: dependency `{}` has an invalid path",
                manifest_path.string(),
                dependency.name
            );
            return false;
        }

        const std::string child_prefix = prefix + (dependency_last ? "    " : "│   ");
        if (!print_manifest(
                child / "mosaic.toml",
                child_prefix,
                lock,
                visited,
                out,
                error,
                false
            )) {
            return false;
        }
    }
    return true;
}

}

bool print_tree(const std::filesystem::path& start, std::ostream& out, std::string& error) {
    const std::optional<std::filesystem::path> manifest = find_project_manifest(start);
    if (!manifest) {
        error = std::format("no mosaic.toml found from {}", start.string());
        return false;
    }

    std::string lock_error;
    const std::optional<Lock> lock = load_lock(manifest->parent_path() / "mosaic.lock", lock_error);
    if (!lock) {
        error = lock_error;
        return false;
    }

    std::set<std::string> visited;
    return print_manifest(*manifest, "", *lock, visited, out, error, true);
}

}
