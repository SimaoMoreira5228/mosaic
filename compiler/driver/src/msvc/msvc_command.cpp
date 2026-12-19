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
        const std::filesystem::path executable =
            std::filesystem::read_symlink("/proc/self/exe", error).parent_path();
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

    std::string manifest_text;
    if (!read_file(manifest_path, manifest_text)) {
        std::cerr << "error: cannot read Microsoft SDK manifest " << manifest_path << '\n';
        return 1;
    }
    const auto manifest_result = lsp::parse_json(manifest_text);
    if (!manifest_result) {
        std::cerr << "error: invalid Microsoft SDK manifest: " << manifest_result.error() << '\n';
        return 1;
    }
    const lsp::Json& manifest = *manifest_result;
    const lsp::Json* files = manifest.find("files");
    if (files == nullptr || !files->is_array()) {
        std::cerr << "error: Microsoft SDK manifest has no `files` array\n";
        return 1;
    }

    if (cache_root.empty()) {
        const char* xdg = std::getenv("XDG_CACHE_HOME");
        const char* home = std::getenv("HOME");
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

    for (const lsp::Json& entry : files->elements()) {
        std::string url;
        std::string relative;
        std::string digest;
        if (!entry.is_object() || !require_string(entry, "url", url) ||
            !require_string(entry, "path", relative) || !require_string(entry, "sha256", digest)) {
            std::cerr << "error: manifest entry needs url, path and sha256\n";
            return 1;
        }

        const std::filesystem::path destination = cache_root / relative;
        std::error_code error;
        std::filesystem::create_directories(destination.parent_path(), error);
        if (error) {
            std::cerr << "error: cannot create " << destination.parent_path().string() << '\n';
            return 1;
        }

        bool verified = false;
        if (std::filesystem::is_regular_file(destination, error)) {
            bool digest_ok = false;
            const std::string existing = file_digest(destination, digest_ok);
            verified = digest_ok && existing == digest;
            if (!verified) {
                std::filesystem::remove(destination, error);
            }
        }

        if (!verified) {
            const int downloaded = run_process({"curl", "-fsSL", "-o", destination.string(), url});
            if (downloaded != 0) {
                std::cerr << "error: failed to download " << url << '\n';
                return 1;
            }
            bool digest_ok = false;
            const std::string actual = file_digest(destination, digest_ok);
            if (!digest_ok || actual != digest) {
                std::filesystem::remove(destination, error);
                std::cerr << "error: SHA-256 mismatch for " << relative << '\n';
                return 1;
            }
        }
        output << "verified " << relative << '\n';
    }

    output << "Microsoft SDK stored at " << cache_root.string() << '\n';
    return 0;
}

}
