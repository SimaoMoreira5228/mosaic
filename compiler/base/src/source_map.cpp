#include "source_map.hpp"

#include <algorithm>
#include <limits>
#include <utility>

#include "utf8.hpp"

namespace mosaic::base {

SourceFile::SourceFile(std::string path, std::string text) :
    path_(std::move(path)), text_(std::move(text)) {
    line_starts_.push_back(0);
    for (std::size_t i = 0; i < text_.size(); ++i) {
        if (text_[i] == '\n') {
            line_starts_.push_back(static_cast<std::uint32_t>(i + 1));
        }
    }
}

LineColumn SourceFile::line_column(std::uint32_t offset) const {
    const auto after = std::ranges::upper_bound(line_starts_, offset);
    const auto line_index = static_cast<std::uint32_t>(after - line_starts_.begin()) - 1;

    return LineColumn{
        .line = line_index + 1,
        .byte_column = offset - line_starts_[line_index] + 1,
    };
}

std::string_view SourceFile::line_text(std::uint32_t line) const {
    if (line == 0 || line > line_count()) {
        return {};
    }

    const auto begin = line_starts_[line - 1];
    auto end = line < line_count() ? line_starts_[line] : static_cast<std::uint32_t>(text_.size());

    std::string_view view(text_);
    view = view.substr(begin, end - begin);
    while (!view.empty() && (view.back() == '\n' || view.back() == '\r')) {
        view.remove_suffix(1);
    }
    return view;
}

std::string_view SourceFile::slice(Span span) const {
    if (span.end > text_.size() || span.start > span.end) {
        return {};
    }
    return std::string_view(text_).substr(span.start, span.length());
}

std::expected<FileId, SourceMapError> SourceMap::add(std::string path, std::string text) {
    constexpr auto max_offset = std::numeric_limits<std::uint32_t>::max();
    if (text.size() >= max_offset) {
        return std::unexpected(SourceMapError::FileTooLarge);
    }
    if (!is_valid_utf8(text)) {
        return std::unexpected(SourceMapError::InvalidUtf8);
    }
    if (files_.size() >= max_offset) {
        return std::unexpected(SourceMapError::TooManyFiles);
    }

    const FileId id{static_cast<std::uint32_t>(files_.size())};
    files_.emplace_back(std::move(path), std::move(text));
    return id;
}

}
