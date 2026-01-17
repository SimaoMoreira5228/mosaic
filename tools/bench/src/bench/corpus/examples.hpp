#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "bench/corpus/source.hpp"

namespace mosaic::bench {

[[nodiscard]] std::vector<SourceText> load_examples(const std::filesystem::path& directory);

[[nodiscard]] bool compiles_cleanly(const SourceText& source);

[[nodiscard]] std::string with_module_suffix(std::string_view text, std::string_view suffix);

}
