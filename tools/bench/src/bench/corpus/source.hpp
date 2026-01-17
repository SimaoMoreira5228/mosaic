#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace mosaic::bench {

struct SourceText {
    std::string path;
    std::string text;
};

[[nodiscard]] std::size_t count_lines(std::string_view text);

}
