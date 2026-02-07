#include "project/resolve.hpp"

#include <algorithm>
#include <format>
#include <set>
#include <system_error>

#include "project/digest.hpp"
#include "project/git.hpp"
#include "project/lock.hpp"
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

std::string request_of(const Dependency& dependency) {
    if (dependency.rev) {
        return "rev:" + *dependency.rev;
    }
    if (dependency.tag) {
        return "tag:" + *dependency.tag;
    }
    if (dependency.branch) {
        return "branch:" + *dependency.branch;
    }
    return {};
}

struct Context {
    Lock lock;
    std::filesystem::path lock_path;
    std::set<std::string> visited;
    std::set<std::string> seen_sources;
    std::vector<std::string> sources;
    Manifest root;
    bool lock_changed = false;
};

bool collect_package(
    const std::filesystem::path& manifest_path,
    Context& context,
    std::string& error,
    bool is_root
) {
    std::error_code fs_error;
    const std::filesystem::path canonical =
        std::filesystem::weakly_canonical(manifest_path, fs_error);
    const std::string key = (fs_error ? manifest_path : canonical).string();
    if (!context.visited.insert(key).second) {
        return true;
    }

    std::string manifest_error;
    const std::optional<Manifest> manifest = load_manifest(manifest_path, manifest_error);
    if (!manifest) {
        error = std::format("{}: {}", manifest_path.string(), manifest_error);
        return false;
    }

    if (is_root) {
        context.root = *manifest;
    }

    if (!collect_sources(*manifest, context.seen_sources, context.sources, error)) {
        return false;
    }

    for (const Dependency& dependency : manifest->dependencies) {
        std::filesystem::path dependency_root;

        if (dependency.path) {
            const std::filesystem::path root =
                std::filesystem::weakly_canonical(manifest->root / *dependency.path, fs_error);
            if (fs_error) {
                error = std::format(
                    "{}: dependency `{}` has an invalid path `{}`",
                    manifest_path.string(),
                    dependency.name,
                    *dependency.path
                );
                return false;
            }
            dependency_root = root;
        } else {
            if (!dependency.git) {
                error = std::format(
                    "{}: dependency `{}` needs `path` or `git`",
                    manifest_path.string(),
                    dependency.name
                );
                return false;
            }

            const std::string request = request_of(dependency);
            const std::string dir = dependency_dir(dependency);
            const LockEntry* entry = find_lock_entry(context.lock, dependency.name);
            std::string pinned;
            std::string expected;

            if (entry != nullptr) {
                const bool matches = entry->source == "git" && entry->url == *dependency.git &&
                    entry->request == request && entry->dir == dir;
                if (!matches) {
                    error = std::format(
                        "{}: lockfile is out of date for `{}`; run `mosaic update {}`",
                        manifest_path.string(),
                        dependency.name,
                        dependency.name
                    );
                    return false;
                }

                pinned = entry->commit;
                expected = entry->hash;
            }

            std::string git_error;
            const std::optional<GitPackage> package =
                fetch_git_package(dependency, pinned, git_error);
            if (!package) {
                error = std::format(
                    "{}: dependency `{}`: {}",
                    manifest_path.string(),
                    dependency.name,
                    git_error
                );
                return false;
            }

            std::string hash_error;
            const std::optional<std::string> hash = hash_directory(package->root, hash_error);
            if (!hash) {
                error = std::format(
                    "{}: dependency `{}`: {}",
                    manifest_path.string(),
                    dependency.name,
                    hash_error
                );
                return false;
            }

            if (!expected.empty() && *hash != expected) {
                error = std::format(
                    "{}: dependency `{}` does not match mosaic.lock; run `mosaic update {}`",
                    manifest_path.string(),
                    dependency.name,
                    dependency.name
                );
                return false;
            }

            if (entry == nullptr) {
                context.lock.entries.push_back(
                    LockEntry{
                        .name = dependency.name,
                        .source = "git",
                        .url = *dependency.git,
                        .request = request,
                        .commit = package->commit,
                        .dir = dir,
                        .hash = *hash,
                    }
                );
                context.lock_changed = true;
            }

            dependency_root = package->root;
        }

        const std::filesystem::path child = dependency_root / "mosaic.toml";
        if (!std::filesystem::is_regular_file(child, fs_error)) {
            error = std::format(
                "{}: dependency `{}` has no mosaic.toml at {}",
                manifest_path.string(),
                dependency.name,
                dependency_root.string()
            );
            return false;
        }

        if (!collect_package(child, context, error, false)) {
            return false;
        }
    }
    return true;
}

}

std::optional<Project> resolve_manifest(const std::filesystem::path& manifest, std::string& error) {
    Context context;
    context.lock_path = manifest.parent_path() / "mosaic.lock";

    std::string lock_error;
    const std::optional<Lock> lock = load_lock(context.lock_path, lock_error);
    if (!lock) {
        error = std::format("{}: {}", context.lock_path.string(), lock_error);
        return std::nullopt;
    }
    context.lock = *lock;

    if (!collect_package(manifest, context, error, true)) {
        return std::nullopt;
    }

    if (context.lock_changed && !save_lock(context.lock_path, context.lock, lock_error)) {
        error = lock_error;
        return std::nullopt;
    }

    return Project{
        .name = std::move(context.root.name),
        .root = std::move(context.root.root),
        .sources = std::move(context.sources),
    };
}

std::optional<std::filesystem::path> find_project_manifest(const std::filesystem::path& start) {
    return find_manifest(start);
}

std::optional<Project> current_project(std::string& error) {
    std::error_code fs_error;
    const std::filesystem::path cwd = std::filesystem::current_path(fs_error);
    if (fs_error) {
        error = "cannot determine the current directory";
        return std::nullopt;
    }
    return resolve_project(cwd, error);
}

std::optional<Project> resolve_project(const std::filesystem::path& start, std::string& error) {
    const std::optional<std::filesystem::path> manifest = find_manifest(start);
    if (!manifest) {
        error = std::format("no mosaic.toml found from {}", start.string());
        return std::nullopt;
    }
    return resolve_manifest(*manifest, error);
}

bool forget_lock_entry(
    const std::filesystem::path& manifest,
    const std::string& name,
    std::string& error
) {
    const std::filesystem::path lock_path = manifest.parent_path() / "mosaic.lock";
    std::string lock_error;
    const std::optional<Lock> lock = load_lock(lock_path, lock_error);
    if (!lock) {
        error = std::format("{}: {}", lock_path.string(), lock_error);
        return false;
    }

    Lock updated = *lock;
    if (name.empty()) {
        updated.entries.clear();
    } else {
        remove_lock_entry(updated, name);
    }

    if (!save_lock(lock_path, updated, lock_error)) {
        error = lock_error;
        return false;
    }
    return true;
}

}
