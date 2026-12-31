#include "lsp/protocol/uri.hpp"

#include <cctype>
#include <cstdio>

namespace mosaic::lsp {

namespace {

int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

std::string percent_decode(std::string_view value) {
    std::string out;
    out.reserve(value.size());

    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%' && i + 2 < value.size()) {
            const int high = hex_digit(value[i + 1]);
            const int low = hex_digit(value[i + 2]);
            if (high >= 0 && low >= 0) {
                out.push_back(static_cast<char>((high << 4) | low));
                i += 2;
                continue;
            }
        }
        out.push_back(value[i]);
    }
    return out;
}

bool is_unreserved(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
        c == '.' || c == '_' || c == '~' || c == '/';
}

}

std::string uri_to_path(std::string_view uri) {
    constexpr std::string_view scheme = "file://";
    if (!uri.starts_with(scheme)) {
        return std::string(uri);
    }

    std::string_view rest = uri.substr(scheme.size());
    if (!rest.empty() && rest.front() != '/') {
        const std::size_t slash = rest.find('/');
        if (slash == std::string_view::npos) {
            return percent_decode(rest);
        }
        rest = rest.substr(slash);
    }
    std::string path = percent_decode(rest);
    if (path.size() >= 4 && path[0] == '/' &&
        std::isalpha(static_cast<unsigned char>(path[1])) != 0 && path[2] == ':' &&
        (path[3] == '/' || path[3] == '\\')) {
        path.erase(path.begin());
    }
    return path;
}

std::string path_to_uri(std::string_view path) {
    if (path.starts_with("file://")) {
        return std::string(path);
    }
    std::string normalized(path);
    for (char& character : normalized) {
        if (character == '\\') {
            character = '/';
        }
    }
    const bool drive_path = normalized.size() >= 3 &&
        std::isalpha(static_cast<unsigned char>(normalized[0])) != 0 && normalized[1] == ':' &&
        normalized[2] == '/';
    const bool rooted = !normalized.empty() && normalized.front() == '/';
    if (!drive_path && !rooted) {
        return std::string(path);
    }

    std::string uri = "file://";
    if (drive_path) {
        uri.push_back('/');
    }
    uri.reserve(uri.size() + normalized.size());
    for (const char c : normalized) {
        const auto byte = static_cast<unsigned char>(c);
        if (is_unreserved(byte) || c == ':') {
            uri.push_back(c);
            continue;
        }
        char encoded[4] = {};
        std::snprintf(encoded, sizeof(encoded), "%%%02X", static_cast<unsigned>(byte));
        uri += encoded;
    }
    return uri;
}

}
