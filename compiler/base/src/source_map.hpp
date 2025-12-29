#pragma once

#include <cstdint>
#include <deque>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "span.hpp"

namespace mosaic::base {

struct LineColumn {
    std::uint32_t line = 1;
    std::uint32_t byte_column = 1;
};

class SourceFile {
  public:
    SourceFile(std::string path, std::string text);

    [[nodiscard]] std::string_view path() const {
        return path_;
    }

    [[nodiscard]] std::string_view text() const {
        return text_;
    }

    [[nodiscard]] std::uint32_t line_count() const {
        return static_cast<std::uint32_t>(line_starts_.size());
    }

    [[nodiscard]] LineColumn line_column(std::uint32_t offset) const;

    [[nodiscard]] std::string_view line_text(std::uint32_t line) const;

    [[nodiscard]] std::string_view slice(Span span) const;

  private:
    std::string path_;
    std::string text_;
    std::vector<std::uint32_t> line_starts_;
};

enum class SourceMapError : std::uint8_t {
    FileTooLarge,
    TooManyFiles,
    InvalidUtf8,
};

class SourceMap {
  public:
    [[nodiscard]] std::expected<FileId, SourceMapError> add(std::string path, std::string text);

    [[nodiscard]] const SourceFile& file(FileId id) const {
        return files_[id.value];
    }

    [[nodiscard]] std::size_t size() const {
        return files_.size();
    }

  private:
    std::deque<SourceFile> files_;
};

}
