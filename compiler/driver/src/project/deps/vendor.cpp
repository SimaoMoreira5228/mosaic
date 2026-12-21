#include "project/deps/vendor.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

#include "project/deps/git.hpp"
#include "project/deps/resolve.hpp"
#include "project/package/lock.hpp"
#include "project/package/manifest.hpp"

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

bool copy_package_path_dependencies(
    const std::filesystem::path& source_root,
    const std::filesystem::path& destination_root,
    const std::filesystem::path& vendor_root,
    std::set<std::string>& copied,
    std::string& error
) {
    std::error_code fs_error;
    const std::filesystem::path canonical_source =
        std::filesystem::weakly_canonical(source_root, fs_error);
    const std::string key = (fs_error ? source_root : canonical_source).string();
    if (!copied.insert(key).second) {
        return true;
    }

    std::string manifest_error;
    const std::optional<Manifest> source_manifest =
        load_manifest(source_root / "mosaic.toml", manifest_error);
    if (!source_manifest) {
        error = std::format("{}: {}", (source_root / "mosaic.toml").string(), manifest_error);
        return false;
    }

    const std::filesystem::path normalized_vendor = vendor_root.lexically_normal();
    for (const Dependency& dependency : source_manifest->dependencies) {
        if (!dependency.path) {
            continue;
        }
        const std::filesystem::path child_source =
            std::filesystem::weakly_canonical(source_root / *dependency.path, fs_error);
        if (fs_error || !std::filesystem::is_directory(child_source, fs_error)) {
            error = std::format(
                "{}: dependency `{}` has an invalid path `{}`",
                (source_root / "mosaic.toml").string(),
                dependency.name,
                *dependency.path
            );
            return false;
        }
        const std::filesystem::path relative = child_source.lexically_relative(canonical_source);
        const std::filesystem::path child_destination =
            (destination_root / relative).lexically_normal();
        const std::filesystem::path normalized_child = child_destination.lexically_normal();
        const auto [vendor_end, child_end] = std::mismatch(
            normalized_vendor.begin(),
            normalized_vendor.end(),
            normalized_child.begin(),
            normalized_child.end()
        );
        if (vendor_end != normalized_vendor.end() || child_end == normalized_child.begin()) {
            error = std::format(
                "{}: dependency `{}` escapes the vendor directory",
                (source_root / "mosaic.toml").string(),
                dependency.name
            );
            return false;
        }
        if (!copy_package(child_source, child_destination, error)) {
            return false;
        }
        if (!copy_package_path_dependencies(
                child_source,
                child_destination,
                vendor_root,
                copied,
                error
            )) {
            return false;
        }
    }
    return true;
}

bool rewrite_manifest(
    const std::filesystem::path& path,
    const std::map<std::string, std::string>& replacements,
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
        const auto replacement = replacements.find(key);
        if (replacement == replacements.end()) {
            continue;
        }

        const std::size_t indent = text.find_first_not_of(" \t");
        std::string replacement_line = text.substr(0, indent);
        replacement_line += key;
        replacement_line += " = { path = \"";
        replacement_line += replacement->second;
        replacement_line += "\" }";
        text = std::move(replacement_line);
        found.insert(key);
    }

    for (const auto& [name, target] : replacements) {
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

    std::vector<std::filesystem::path> pending;
    pending.push_back(*manifest);

    std::set<std::string> visited;
    std::set<std::string> vendored;

    while (!pending.empty()) {
        const std::filesystem::path target = pending.back();
        pending.pop_back();

        std::error_code fs_error;
        const std::filesystem::path canonical = std::filesystem::weakly_canonical(target, fs_error);
        if (!visited.insert((fs_error ? target : canonical).string()).second) {
            continue;
        }

        std::string target_error;
        const std::optional<Manifest> target_manifest = load_manifest(target, target_error);
        if (!target_manifest) {
            error = std::format("{}: {}", target.string(), target_error);
            return false;
        }

        std::map<std::string, std::string> rewrite;

        for (const Dependency& declared : target_manifest->dependencies) {
            const Dependency* patch = nullptr;
            for (const Dependency& candidate : parsed->patches) {
                if (candidate.name == declared.name) {
                    patch = &candidate;
                }
            }

            const Dependency& dependency = patch != nullptr ? *patch : declared;
            if (dependency.path) {
                const std::filesystem::path base =
                    patch != nullptr ? parsed->root : target_manifest->root;
                const std::filesystem::path child =
                    std::filesystem::weakly_canonical(base / *dependency.path, fs_error);
                if (fs_error) {
                    error = std::format(
                        "{}: dependency `{}` has an invalid path `{}`",
                        target.string(),
                        declared.name,
                        *dependency.path
                    );
                    return false;
                }
                pending.push_back(child / "mosaic.toml");
                continue;
            }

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
                std::set<std::string> copied_path_dependencies;
                if (!copy_package_path_dependencies(
                        package->root,
                        destination,
                        manifest->parent_path() / "vendor",
                        copied_path_dependencies,
                        error
                    )) {
                    return false;
                }
                vendored.insert(declared.name);
                pending.push_back(destination / "mosaic.toml");
            }

            const std::filesystem::path destination =
                manifest->parent_path() / "vendor" / declared.name;
            const std::filesystem::path relative =
                destination.lexically_relative(target.parent_path());
            rewrite.insert({declared.name, relative.generic_string()});
        }

        if (!rewrite.empty() && !rewrite_manifest(target, rewrite, error)) {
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
