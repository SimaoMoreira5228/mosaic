#include "project/deps/git.hpp"

#include <cctype>
#include <cstdlib>
#include <format>
#include <fstream>
#include <string_view>
#include <vector>

#include "build/compiler.hpp"
#include "project/package/digest.hpp"

namespace mosaic::driver {

namespace {

std::optional<std::filesystem::path> cache_root(std::string& error) {
    const char* override = std::getenv("MOSAIC_CACHE_DIR");
    if (override != nullptr && *override != '\0') {
        return std::filesystem::path(override);
    }

    const char* xdg = std::getenv("XDG_CACHE_HOME");
    if (xdg != nullptr && *xdg != '\0') {
        return std::filesystem::path(xdg) / "mosaic";
    }

    const char* home = std::getenv("HOME");
#ifdef _WIN32
    if (home == nullptr || *home == '\0') {
        home = std::getenv("USERPROFILE");
    }
#endif
    if (home == nullptr || *home == '\0') {
        error = "cannot locate a cache directory; set MOSAIC_CACHE_DIR";
        return std::nullopt;
    }
    return std::filesystem::path(home) / ".cache" / "mosaic";
}

std::string url_key(std::string_view url) {
    return sha256_hex(std::as_bytes(std::span(url))).substr(0, 16);
}

bool run_git(const std::vector<std::string>& arguments, std::string& error) {
    std::vector<std::string> command{"git"};
    command.insert(command.end(), arguments.begin(), arguments.end());

    const int result = run_process(command);
    if (result == 0) {
        return true;
    }

    std::string joined;
    for (const std::string& argument : arguments) {
        joined += ' ';
        joined += argument;
    }
    error = std::format("git{} failed with exit code {}", joined, result);
    return false;
}

bool is_hash(std::string_view text) {
    if (text.size() != 40 && text.size() != 64) {
        return false;
    }
    for (const char character : text) {
        if (!std::isxdigit(static_cast<unsigned char>(character))) {
            return false;
        }
    }
    return true;
}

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

std::optional<std::string>
resolve_fetch_head(const std::filesystem::path& repo, std::string& error) {
    const std::optional<std::string> output = capture_process(
        {"git", "-C", repo.string(), "rev-parse", "--verify", "FETCH_HEAD^{commit}"}
    );
    if (!output) {
        error = "git could not read the fetched commit";
        return std::nullopt;
    }

    std::string commit = trim(*output);
    if (!is_hash(commit)) {
        error = std::format("git returned an invalid commit `{}`", commit);
        return std::nullopt;
    }
    return commit;
}

std::optional<std::string> resolve_commit(
    const std::filesystem::path& cache,
    const std::string& url,
    const std::string& ref,
    std::string& error
) {
    const std::string key = url_key(url);
    const std::filesystem::path repo = cache / "git" / key / "repo";

    std::error_code fs_error;
    std::filesystem::create_directories(repo.parent_path(), fs_error);
    if (fs_error) {
        error = std::format("cannot create {}", repo.parent_path().string());
        return std::nullopt;
    }

    if (!std::filesystem::is_directory(repo / ".git", fs_error)) {
        if (!run_git({"init", "--quiet", repo.string()}, error) ||
            !run_git({"-C", repo.string(), "remote", "add", "origin", url}, error)) {
            return std::nullopt;
        }
    }

    if (!run_git({"-C", repo.string(), "fetch", "--quiet", "--depth", "1", "origin", ref}, error)) {
        return std::nullopt;
    }

    return resolve_fetch_head(repo, error);
}

std::optional<std::filesystem::path> ensure_checkout(
    const std::filesystem::path& cache,
    const std::string& url,
    const std::string& commit,
    const std::string& dir,
    std::string& error
) {
    const std::string key = url_key(url);
    const std::filesystem::path checkout = cache / "checkouts" / key / commit;
    const std::filesystem::path marker = checkout / ".mosaic-commit";

    std::error_code fs_error;
    std::filesystem::create_directories(checkout.parent_path(), fs_error);
    if (fs_error) {
        error = std::format("cannot create {}", checkout.parent_path().string());
        return std::nullopt;
    }

    if (std::filesystem::is_regular_file(marker, fs_error)) {
        std::ifstream stream(marker, std::ios::binary);
        std::string recorded;
        std::getline(stream, recorded);
        if (recorded == commit) {
            std::filesystem::path package = dir.empty() ? checkout : checkout / dir;
            if (std::filesystem::is_directory(package, fs_error)) {
                return package;
            }
        }
    }

    if (!std::filesystem::is_directory(checkout / ".git", fs_error)) {
        if (!run_git({"init", "--quiet", checkout.string()}, error) ||
            !run_git({"-C", checkout.string(), "remote", "add", "origin", url}, error)) {
            return std::nullopt;
        }
    }

    if (!dir.empty()) {
        const std::filesystem::path sparse = checkout / ".git" / "info" / "sparse-checkout";
        std::filesystem::create_directories(sparse.parent_path(), fs_error);
        if (fs_error) {
            error = std::format("cannot create {}", sparse.parent_path().string());
            return std::nullopt;
        }

        std::ofstream stream(sparse, std::ios::binary | std::ios::trunc);
        stream << '/' << dir << "/\n";
        if (!stream) {
            error = std::format("cannot write {}", sparse.string());
            return std::nullopt;
        }

        if (!run_git({"-C", checkout.string(), "config", "core.sparseCheckout", "true"}, error)) {
            return std::nullopt;
        }
    }

    if (!run_git(
            {"-C", checkout.string(), "fetch", "--quiet", "--depth", "1", "origin", commit},
            error
        ) ||
        !run_git(
            {"-C", checkout.string(), "checkout", "--quiet", "--force", "--detach", commit},
            error
        )) {
        return std::nullopt;
    }

    std::ofstream record(marker, std::ios::binary | std::ios::trunc);
    record << commit << '\n';
    if (!record) {
        error = std::format("cannot write {}", marker.string());
        return std::nullopt;
    }

    return dir.empty() ? checkout : checkout / dir;
}

bool safe_dir(std::string_view dir, std::string& error) {
    if (dir.empty() || dir == ".") {
        return true;
    }

    const std::filesystem::path path(dir);
    if (path.is_absolute()) {
        error = "a git dependency `dir` must be relative";
        return false;
    }

    for (const std::filesystem::path& part : path) {
        if (part == "..") {
            error = "a git dependency `dir` cannot contain `..`";
            return false;
        }
    }
    return true;
}

}

std::string dependency_dir(const Dependency& dependency) {
    if (!dependency.dir) {
        return {};
    }

    std::string dir = *dependency.dir;
    while (dir.starts_with("./")) {
        dir.erase(0, 2);
    }
    while (dir.ends_with('/')) {
        dir.pop_back();
    }
    return dir;
}

std::optional<GitPackage> fetch_git_package(
    const Dependency& dependency,
    const std::string& pinned_commit,
    std::string& error
) {
    if (!dependency.git || dependency.git->empty()) {
        error = "a git dependency needs a URL";
        return std::nullopt;
    }

    const std::string dir = dependency_dir(dependency);
    if (!safe_dir(dir, error)) {
        return std::nullopt;
    }

    const std::optional<std::filesystem::path> cache = cache_root(error);
    if (!cache) {
        return std::nullopt;
    }

    std::string commit = pinned_commit;
    if (commit.empty()) {
        std::string ref;
        if (dependency.rev) {
            ref = *dependency.rev;
        } else if (dependency.tag) {
            ref = "refs/tags/" + *dependency.tag;
        } else if (dependency.branch) {
            ref = "refs/heads/" + *dependency.branch;
        } else {
            error = "a git dependency needs `rev`, `tag` or `branch`";
            return std::nullopt;
        }

        const std::optional<std::string> resolved =
            resolve_commit(*cache, *dependency.git, ref, error);
        if (!resolved) {
            return std::nullopt;
        }
        commit = *resolved;
    }

    const std::optional<std::filesystem::path> root =
        ensure_checkout(*cache, *dependency.git, commit, dir, error);
    if (!root) {
        return std::nullopt;
    }

    return GitPackage{.commit = commit, .root = *root};
}

}
