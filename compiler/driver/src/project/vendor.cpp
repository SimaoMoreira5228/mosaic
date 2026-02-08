#include "project/vendor.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

#include "project/git.hpp"
#include "project/lock.hpp"
#include "project/manifest.hpp"
#include "project/resolve.hpp"

namespace mosaic::driver {

namespace {

std::string trim(std::string_view text) {
    std::size_t first = 0;
    while (first < text.size() && std::isspace(static_cast<unsigned char>(text[first]))) {
        ++first;
    }

    std::size_t last = text.size();
    while (last > first && std::isspace(static_cast<unsigned char>(text[last - 1]))) {
        --last;
    }
    return std::string(text.substr(first, last - first));
}

bool safe_name(std::string_view name, std::string& error) {
    if (name.empty() || name == "." || name == "..") {
        error = "a dependency name cannot be used as a vendor directory";
        return false;
    }
    if (name.find('/') != std::string_view::npos || name.find('\\') != std::string_view::npos) {
        error = std::format("dependency name `{}` contains a path separator", name);
        return false;
    }
    return true;
}

bool copy_package(
    const std::filesystem::path& source,
    const std::filesystem::path& destination,
    std::string& error
) {
    std::error_code fs_error;
    std::filesystem::remove_all(destination, fs_error);
    std::filesystem::create_directories(destination, fs_error);
    if (fs_error) {
        error = std::format("cannot create {}", destination.string());
        return false;
    }

    for (auto iterator = std::filesystem::recursive_directory_iterator(
             source,
             std::filesystem::directory_options::skip_permission_denied,
             fs_error
         );
         iterator != std::filesystem::recursive_directory_iterator();
         ++iterator) {
        const std::string name = iterator->path().filename().string();
        if (iterator->is_directory(fs_error)) {
            if (name == ".git" || name == "build" || name == "target") {
                iterator.disable_recursion_pending();
                continue;
            }
        }

        const std::filesystem::path relative = iterator->path().lexically_relative(source);
        const std::filesystem::path target = destination / relative;

        if (iterator->is_directory(fs_error)) {
            std::filesystem::create_directories(target, fs_error);
        } else if (iterator->is_regular_file(fs_error)) {
            std::filesystem::create_directories(target.parent_path(), fs_error);
            std::filesystem::copy_file(
                iterator->path(),
                target,
                std::filesystem::copy_options::overwrite_existing,
                fs_error
            );
        }

        if (fs_error) {
            error = std::format("cannot copy {}", iterator->path().string());
            return false;
        }
    }
    return true;
}

bool rewrite_manifest(
    const std::filesystem::path& path,
    const std::set<std::string>& vendored,
    std::string_view prefix,
    std::string& error
) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = std::format("cannot read {}", path.string());
        return false;
    }

    std::vector<std::string> lines;
    std::string line;
    while (std::getline(input, line)) {
        lines.push_back(line);
    }

    bool dependencies = false;
    std::set<std::string> found;

    for (std::string& text : lines) {
        const std::size_t comment = text.find('#');
        const std::string stripped = trim(
            comment == std::string::npos ? std::string_view(text)
                                         : std::string_view(text).substr(0, comment)
        );

        if (stripped == "[dependencies]") {
            dependencies = true;
            continue;
        }
        if (!stripped.empty() && stripped.front() == '[') {
            dependencies = false;
            continue;
        }
        if (!dependencies) {
            continue;
        }

        const std::size_t equals = stripped.find('=');
        if (equals == std::string::npos) {
            continue;
        }

        const std::string key = trim(std::string_view(stripped).substr(0, equals));
        if (!vendored.contains(key)) {
            continue;
        }

        const std::size_t indent = text.find_first_not_of(" \t");
        std::string replacement = text.substr(0, indent);
        replacement += key;
        replacement += " = { path = \"";
        replacement += prefix;
        replacement += key;
        replacement += "\" }";
        text = std::move(replacement);
        found.insert(key);
    }

    for (const std::string& name : vendored) {
        if (!found.contains(name)) {
            error =
                std::format("cannot find the dependency line for `{}` in {}", name, path.string());
            return false;
        }
    }

    const std::filesystem::path temporary = path.string() + ".tmp";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) {
        error = std::format("cannot write {}", temporary.string());
        return false;
    }

    for (const std::string& text : lines) {
        output << text << '\n';
    }
    output.close();

    std::error_code fs_error;
    std::filesystem::remove(path, fs_error);
    std::filesystem::rename(temporary, path, fs_error);
    if (fs_error) {
        error = std::format("cannot replace {}", path.string());
        return false;
    }
    return true;
}

}

bool vendor_project(const std::filesystem::path& start, std::string& error) {
    const std::optional<std::filesystem::path> manifest = find_project_manifest(start);
    if (!manifest) {
        error = std::format("no mosaic.toml found from {}", start.string());
        return false;
    }

    std::string resolve_error;
    if (!resolve_manifest(*manifest, resolve_error)) {
        error = resolve_error;
        return false;
    }

    std::string manifest_error;
    const std::optional<Manifest> parsed = load_manifest(*manifest, manifest_error);
    if (!parsed) {
        error = std::format("{}: {}", manifest->string(), manifest_error);
        return false;
    }

    std::string lock_error;
    const std::optional<Lock> lock = load_lock(manifest->parent_path() / "mosaic.lock", lock_error);
    if (!lock) {
        error = lock_error;
        return false;
    }

    struct Target {
        std::filesystem::path manifest;
        std::string prefix;
    };

    std::vector<Target> pending;
    pending.push_back(Target{.manifest = *manifest, .prefix = "vendor/"});

    std::set<std::string> visited;
    std::set<std::string> vendored;

    while (!pending.empty()) {
        const Target target = pending.back();
        pending.pop_back();

        std::error_code fs_error;
        const std::filesystem::path canonical =
            std::filesystem::weakly_canonical(target.manifest, fs_error);
        if (!visited.insert((fs_error ? target.manifest : canonical).string()).second) {
            continue;
        }

        std::string target_error;
        const std::optional<Manifest> target_manifest =
            load_manifest(target.manifest, target_error);
        if (!target_manifest) {
            error = std::format("{}: {}", target.manifest.string(), target_error);
            return false;
        }

        std::set<std::string> rewrite;

        for (const Dependency& declared : target_manifest->dependencies) {
            const Dependency* patch = nullptr;
            if (target.manifest == *manifest) {
                for (const Dependency& candidate : parsed->patches) {
                    if (candidate.name == declared.name) {
                        patch = &candidate;
                    }
                }
            }

            const Dependency& dependency = patch != nullptr ? *patch : declared;
            if (!dependency.git) {
                continue;
            }

            if (!safe_name(declared.name, error)) {
                return false;
            }

            if (!vendored.contains(declared.name)) {
                const LockEntry* entry = find_lock_entry(*lock, declared.name);
                if (entry == nullptr) {
                    error = std::format(
                        "dependency `{}` has no lockfile entry; run `mosaic check` first",
                        declared.name
                    );
                    return false;
                }

                std::string git_error;
                const std::optional<GitPackage> package =
                    fetch_git_package(dependency, entry->commit, git_error);
                if (!package) {
                    error = std::format("dependency `{}`: {}", declared.name, git_error);
                    return false;
                }

                const std::filesystem::path destination =
                    manifest->parent_path() / "vendor" / declared.name;
                if (!copy_package(package->root, destination, error)) {
                    return false;
                }
                vendored.insert(declared.name);
                pending.push_back(
                    Target{
                        .manifest = destination / "mosaic.toml",
                        .prefix = "../",
                    }
                );
            }

            rewrite.insert(declared.name);
        }

        if (!rewrite.empty() && !rewrite_manifest(target.manifest, rewrite, target.prefix, error)) {
            return false;
        }
    }

    if (vendored.empty()) {
        return true;
    }

    Lock updated = *lock;
    for (const std::string& name : vendored) {
        remove_lock_entry(updated, name);
    }
    if (!save_lock(manifest->parent_path() / "mosaic.lock", updated, lock_error)) {
        error = lock_error;
        return false;
    }
    return true;
}

}
