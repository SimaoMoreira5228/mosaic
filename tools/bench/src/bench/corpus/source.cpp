#include "bench/corpus/source.hpp"

#include <algorithm>

namespace mosaic::bench {

std::size_t count_lines(std::string_view text) {
    if (text.empty()) {
        return 0;
    }

    const auto newlines = static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n'));
    return text.back() == '\n' ? newlines : newlines + 1;
}

}
