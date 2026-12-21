#pragma once

#include <span>
#include <string_view>

namespace mosaic::stdlib {

struct Module {
    std::string_view name;
    std::string_view path;
    std::string_view text;
};

struct SupportFile {
    std::string_view name;
    std::string_view path;
    std::string_view text;
};

[[nodiscard]] std::span<const Module> modules();

[[nodiscard]] const Module* find(std::string_view name);

[[nodiscard]] std::span<const SupportFile> support_files();

[[nodiscard]] const SupportFile* find_support(std::string_view name);

}
