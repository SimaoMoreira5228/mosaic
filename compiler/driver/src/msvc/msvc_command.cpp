#include "msvc/msvc_command.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include "build/compiler.hpp"
#include "lsp/protocol/json.hpp"
#include "project/package/digest.hpp"
#include "target.hpp"

#ifndef MOSAIC_TOOLCHAIN_MANIFEST_DIR
#define MOSAIC_TOOLCHAIN_MANIFEST_DIR ""
#endif

namespace mosaic::driver {

namespace {

constexpr std::string_view license_notice =
    "Microsoft Visual C++ Redistributable and Windows SDK components are licensed by "
    "Microsoft Corporation under the Microsoft Software License Terms. Mosaic does not "
    "redistribute these files. Running this command downloads them from Microsoft and "
    "requires accepting those terms; see https://visualstudio.microsoft.com/licensing/.\n";

bool read_file(const std::filesystem::path& path, std::string& text) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    text.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    return !stream.bad();
}

std::string file_digest(const std::filesystem::path& path, bool& ok) {
    std::string bytes;
    if (!read_file(path, bytes)) {
        ok = false;
        return {};
    }
    Sha256 hash;
    hash.update(std::as_bytes(std::span<const char>(bytes)));
    ok = true;
    return hash.finish();
}

bool require_string(const lsp::Json& object, std::string_view key, std::string& value) {
    const lsp::Json* member = object.find(key);
    if (member == nullptr || !member->is_string()) {
        return false;
    }
    value = member->as_string();
    return true;
}

bool download_verified(
    const std::filesystem::path& destination,
    std::string_view url,
    std::string_view digest,
    std::string& error
) {
    std::error_code filesystem_error;
    std::filesystem::create_directories(destination.parent_path(), filesystem_error);
    if (filesystem_error) {
        error = "cannot create " + destination.parent_path().string();
        return false;
    }

    bool digest_ok = false;
    if (std::filesystem::is_regular_file(destination, filesystem_error) &&
        file_digest(destination, digest_ok) == digest) {
        return true;
    }
    std::filesystem::remove(destination, filesystem_error);

    const int status = run_process({"curl", "-fsSL", "-o", destination.string(), std::string(url)});
    if (status != 0) {
        error = "failed to download " + std::string(url);
        return false;
    }

    const std::string actual = file_digest(destination, digest_ok);
    if (!digest_ok || actual != digest) {
        std::filesystem::remove(destination, filesystem_error);
        error = "SHA-256 mismatch for " + destination.filename().string();
        return false;
    }
    return true;
}

bool load_json_file(const std::filesystem::path& path, lsp::Json& value, std::string& error) {
    std::string text;
    if (!read_file(path, text)) {
        error = "cannot read " + path.string();
        return false;
    }
    const auto parsed = lsp::parse_json(text);
    if (!parsed) {
        error = "invalid JSON in " + path.string() + ": " + parsed.error();
        return false;
    }
    value = *parsed;
    return true;
}

bool glob_match(std::string_view pattern, std::string_view text) {
    std::size_t pattern_index = 0;
    std::size_t text_index = 0;
    std::size_t star = std::string_view::npos;
    std::size_t matched = 0;

    while (text_index < text.size()) {
        if (pattern_index < pattern.size() &&
            (pattern[pattern_index] == '?' || pattern[pattern_index] == text[text_index])) {
            ++pattern_index;
            ++text_index;
        } else if (pattern_index < pattern.size() && pattern[pattern_index] == '*') {
            star = pattern_index++;
            matched = text_index;
        } else if (star != std::string_view::npos) {
            pattern_index = star + 1;
            matched += 1;
            text_index = matched;
        } else {
            return false;
        }
    }
    while (pattern_index < pattern.size() && pattern[pattern_index] == '*') {
        ++pattern_index;
    }
    return pattern_index == pattern.size();
}

bool selected_package(const lsp::Json* selection, std::string_view package) {
    if (selection == nullptr || !selection->is_array() || selection->elements().empty()) {
        return true;
    }
    for (const lsp::Json& entry : selection->elements()) {
        if (entry.is_string() && glob_match(entry.as_string(), package)) {
            return true;
        }
    }
    return false;
}

struct Artifact {
    std::string url;
    std::string relative;
    std::string digest;
};

bool collect_package_artifacts(
    const lsp::Json& manifest,
    const lsp::Json* selection,
    std::vector<Artifact>& artifacts,
    std::string& error,
    std::ostream& output
) {
    const lsp::Json* packages = manifest.find("packages");
    if (packages == nullptr || !packages->is_array()) {
        error = "Microsoft manifest has no `packages` array";
        return false;
    }

    std::size_t matched = 0;
    for (const lsp::Json& package : packages->elements()) {
        if (!package.is_object()) {
            continue;
        }
        std::string id;
        if (!require_string(package, "id", id)) {
            continue;
        }
        if (!selected_package(selection, id)) {
            continue;
        }
        const lsp::Json* payloads = package.find("payloads");
        if (payloads == nullptr || !payloads->is_array()) {
            continue;
        }
        for (const lsp::Json& payload : payloads->elements()) {
            if (!payload.is_object()) {
                continue;
            }
            Artifact artifact;
            std::string file_name;
            if (!require_string(payload, "url", artifact.url) ||
                !require_string(payload, "fileName", file_name) ||
                !require_string(payload, "sha256", artifact.digest)) {
                error = "payload of package '" + id + "' needs url, fileName and sha256";
                return false;
            }
            artifact.relative = "packages/" + id + "/" + file_name;
            output << "resolved " << id << ": " << file_name << " " << artifact.digest << '\n';
            artifacts.push_back(std::move(artifact));
            ++matched;
        }
    }
    if (matched == 0) {
        error = "no Microsoft SDK payloads matched the manifest selection";
        return false;
    }
    return true;
}

bool resolve_channel(
    const lsp::Json& root,
    const lsp::Json& channel_config,
    const std::filesystem::path& cache_root,
    std::vector<Artifact>& artifacts,
    std::string& error,
    std::ostream& output
) {
    std::string manifest_url;
    if (!require_string(channel_config, "manifest", manifest_url)) {
        error = "channel manifest needs a `manifest` URL";
        return false;
    }
    std::string manifest_digest;
    const lsp::Json* digest_member = channel_config.find("sha256");
    if (digest_member != nullptr && digest_member->is_string()) {
        manifest_digest = digest_member->as_string();
    }

    const std::filesystem::path channel_path =
        cache_root / "manifests" / "VisualStudio.channel.json";
    std::string download_error;
    if (manifest_digest.empty()) {
        error = "channel manifest needs a pinned `sha256`";
        return false;
    }
    if (!download_verified(channel_path, manifest_url, manifest_digest, download_error)) {
        error = download_error;
        return false;
    }
    output << "verified " << channel_path.filename().string() << '\n';

    lsp::Json channel;
    if (!load_json_file(channel_path, channel, error)) {
        return false;
    }

    std::vector<Artifact> manifests;
    const lsp::Json* items = channel.find("channelItems");
    if (items != nullptr && items->is_array()) {
        for (const lsp::Json& item : items->elements()) {
            if (!item.is_object()) {
                continue;
            }
            const lsp::Json* payloads = item.find("payloads");
            if (payloads == nullptr || !payloads->is_array()) {
                continue;
            }
            std::string type;
            const lsp::Json* type_member = item.find("type");
            if (type_member != nullptr && type_member->is_string()) {
                type = type_member->as_string();
            }
            for (const lsp::Json& payload : payloads->elements()) {
                if (!payload.is_object()) {
                    continue;
                }
                std::string url;
                std::string file_name;
                std::string digest;
                if (!require_string(payload, "url", url) ||
                    !require_string(payload, "fileName", file_name) ||
                    !require_string(payload, "sha256", digest)) {
                    continue;
                }
                if (const lsp::Json* overrides = channel_config.find("payloads");
                    overrides != nullptr && overrides->is_object()) {
                    const lsp::Json* pinned = overrides->find(file_name);
                    if (pinned != nullptr && pinned->is_string()) {
                        digest = pinned->as_string();
                    }
                }
                if (type == "Manifest" || file_name.ends_with(".vsman")) {
                    manifests.push_back(
                        Artifact{
                            .url = std::move(url),
                            .relative = "manifests/" + file_name,
                            .digest = std::move(digest),
                        }
                    );
                }
            }
        }
    }

    if (manifests.empty()) {
        if (const lsp::Json* packages = root.find("packages"); packages != nullptr) {
            return collect_package_artifacts(root, root.find("packages"), artifacts, error, output);
        }
        error = "channel manifest contains no Visual Studio manifest payload";
        return false;
    }

    const lsp::Json* selection = root.find("packages");
    for (const Artifact& manifest_artifact : manifests) {
        const std::filesystem::path manifest_path = cache_root / manifest_artifact.relative;
        if (!download_verified(
                manifest_path,
                manifest_artifact.url,
                manifest_artifact.digest,
                download_error
            )) {
            error = download_error;
            return false;
        }
        output << "verified " << manifest_path.filename().string() << '\n';

        lsp::Json vs_manifest;
        if (!load_json_file(manifest_path, vs_manifest, error)) {
            return false;
        }
        if (!collect_package_artifacts(vs_manifest, selection, artifacts, error, output)) {
            return false;
        }
    }
    return true;
}

}

int msvc_sdk_command(const std::vector<std::string>& arguments, std::ostream& output) {
    std::string target = "x86_64-windows-msvc";
    std::string manifest_path;
    std::filesystem::path cache_root;
    bool accept_license = false;

    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (argument == "--accept-license") {
            accept_license = true;
        } else if (argument == "--target" && i + 1 < arguments.size()) {
            target = arguments[++i];
        } else if (argument.starts_with("--target=")) {
            target = argument.substr(9);
        } else if (argument == "--manifest" && i + 1 < arguments.size()) {
            manifest_path = arguments[++i];
        } else if (argument.starts_with("--manifest=")) {
            manifest_path = argument.substr(11);
        } else if (argument == "--cache-dir" && i + 1 < arguments.size()) {
            cache_root = arguments[++i];
        } else if (argument.starts_with("--cache-dir=")) {
            cache_root = argument.substr(12);
        } else {
            std::cerr << "error: unknown fetch-msvc-sdk option '" << argument << "'\n";
            return 2;
        }
    }

    const auto parsed = base::Target::parse(target);
    if (!parsed) {
        std::cerr << "error: unknown target '" << target << "'\n";
        return 2;
    }
    if (parsed->libc != base::TargetLibc::Msvc || parsed->os != base::TargetOs::Windows) {
        std::cerr << "error: fetch-msvc-sdk only supports Windows MSVC targets\n";
        return 2;
    }

    output << license_notice;
    if (!accept_license) {
        std::cerr << "error: pass --accept-license to download the Microsoft SDK\n";
        return 1;
    }
    if (manifest_path.empty()) {
        const char* configured = std::getenv("MOSAIC_MSVC_MANIFEST");
        if (configured != nullptr && *configured != '\0') {
            manifest_path = configured;
        }
    }
    if (manifest_path.empty()) {
        std::error_code error;
#ifdef _WIN32
        wchar_t module_path[32768];
        const DWORD module_length = GetModuleFileNameW(nullptr, module_path, 32768);
        const std::filesystem::path executable = module_length == 0 || module_length >= 32768
            ? std::filesystem::path{}
            : std::filesystem::path(module_path, module_path + module_length).parent_path();
#else
        const std::filesystem::path executable =
            std::filesystem::read_symlink("/proc/self/exe", error).parent_path();
#endif
        std::vector<std::filesystem::path> candidates;
        const std::string_view configured_dir = MOSAIC_TOOLCHAIN_MANIFEST_DIR;
        if (!configured_dir.empty()) {
            candidates.push_back(std::filesystem::path(configured_dir) / "msvc.json");
        }
        for (const std::filesystem::path& candidate :
             {executable / ".." / "share" / "mosaic" / "msvc.json",
              executable / ".." / "share" / "mosaic" / "toolchain" / "msvc.json",
              std::filesystem::current_path(error) / "toolchain" / "msvc.json"}) {
            candidates.push_back(candidate);
        }
        for (const std::filesystem::path& candidate : candidates) {
            if (std::filesystem::is_regular_file(candidate, error)) {
                manifest_path = candidate.lexically_normal().string();
                break;
            }
        }
    }
    if (manifest_path.empty()) {
        std::cerr << "error: no Microsoft SDK manifest found; pass --manifest or set "
                     "MOSAIC_MSVC_MANIFEST\n";
        return 1;
    }

    lsp::Json manifest;
    std::string error;
    if (!load_json_file(manifest_path, manifest, error)) {
        std::cerr << "error: " << error << '\n';
        return 1;
    }
    if (!manifest.is_object()) {
        std::cerr << "error: Microsoft SDK manifest must be a JSON object\n";
        return 1;
    }

    if (cache_root.empty()) {
        const char* xdg = std::getenv("XDG_CACHE_HOME");
        const char* home = std::getenv("HOME");
#ifdef _WIN32
        if (home == nullptr || *home == '\0') {
            home = std::getenv("USERPROFILE");
        }
#endif
        if (xdg != nullptr && *xdg != '\0') {
            cache_root = std::filesystem::path(xdg) / "mosaic" / "msvc";
        } else if (home != nullptr && *home != '\0') {
            cache_root = std::filesystem::path(home) / ".cache" / "mosaic" / "msvc";
        } else {
            std::cerr << "error: cannot choose a cache directory for the Microsoft SDK\n";
            return 1;
        }
    }
    cache_root /= target;

    std::vector<Artifact> artifacts;
    if (const lsp::Json* files = manifest.find("files"); files != nullptr && files->is_array()) {
        for (const lsp::Json& entry : files->elements()) {
            Artifact artifact;
            if (!entry.is_object() || !require_string(entry, "url", artifact.url) ||
                !require_string(entry, "path", artifact.relative) ||
                !require_string(entry, "sha256", artifact.digest)) {
                std::cerr << "error: manifest entry needs url, path and sha256\n";
                return 1;
            }
            artifacts.push_back(std::move(artifact));
        }
    }
    if (const lsp::Json* channel = manifest.find("channel");
        channel != nullptr && channel->is_object()) {
        if (!resolve_channel(manifest, *channel, cache_root, artifacts, error, output)) {
            std::cerr << "error: " << error << '\n';
            return 1;
        }
    }
    if (artifacts.empty()) {
        std::cerr << "error: Microsoft SDK manifest resolved no files\n";
        return 1;
    }

    for (const Artifact& artifact : artifacts) {
        const std::filesystem::path destination = cache_root / artifact.relative;
        if (!download_verified(destination, artifact.url, artifact.digest, error)) {
            std::cerr << "error: " << error << '\n';
            return 1;
        }
        output << "verified " << artifact.relative << '\n';
    }

    output << "Microsoft SDK stored at " << cache_root.string() << '\n';
    return 0;
}

}
