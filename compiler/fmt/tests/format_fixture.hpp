#pragma once

#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "diagnostics.hpp"
#include "format.hpp"
#include "source_map.hpp"

namespace mosaic::fmt {

inline std::expected<std::string, FormatError> try_format(std::string_view text) {
    base::Diagnostics diagnostics;
    return format_source(base::FileId{0}, text, diagnostics);
}

inline std::string format_text(std::string_view text) {
    const auto result = try_format(text);
    if (!result) {
        return "ERROR: " + std::string(format_error_message(result.error()));
    }
    return *result;
}

inline std::string read_text(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

inline std::vector<std::filesystem::path> mos_files(const std::filesystem::path& directory) {
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(directory)) {
        if (entry.path().extension() == ".mos") {
            files.push_back(entry.path());
        }
    }
    return files;
}

}
