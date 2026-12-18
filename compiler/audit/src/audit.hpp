#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mosaic::audit {

struct BinaryInfo {
    std::string path;
    std::string format;
    std::string arch;
    std::vector<std::string> needed;
    std::vector<std::string> rpaths;
    std::vector<std::string> runpaths;
    std::vector<std::string> glibc_versions;
    std::vector<std::string> dylibs;
    std::vector<std::string> imports;
    std::optional<std::string> interpreter;
    std::optional<std::string> min_os;
    std::optional<std::string> subsystem;
};

[[nodiscard]] std::optional<BinaryInfo> inspect_file(const std::string& path, std::string& error);

[[nodiscard]] std::string render_json(const std::vector<BinaryInfo>& binaries);
[[nodiscard]] std::string render_human(const std::vector<BinaryInfo>& binaries);

}
