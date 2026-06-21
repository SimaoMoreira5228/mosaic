#include "lsp/protocol/position.hpp"

#include <string_view>

#include "utf8.hpp"

namespace mosaic::lsp {

Position position_at(const base::SourceFile& file, std::uint32_t offset) {
    const std::uint32_t size = static_cast<std::uint32_t>(file.text().size());
    if (offset > size) {
        offset = size;
    }

    const base::LineColumn where = file.line_column(offset);
    const std::string_view line = file.line_text(where.line);
    const std::size_t byte_column = where.byte_column > 0 ? where.byte_column - 1 : 0;

    std::uint32_t character = 0;
    std::size_t index = 0;
    while (index < byte_column && index < line.size()) {
        const auto lead = static_cast<unsigned char>(line[index]);
        const std::size_t length = base::utf8_sequence_length(lead);
        if (length == 0 || index + length > line.size()) {
            ++index;
            ++character;
            continue;
        }
        character += lead >= 0xF0U ? 2U : 1U;
        index += length;
    }

    return Position{
        .line = where.line - 1,
        .character = character,
    };
}

Range range_of(const base::SourceFile& file, base::Span span) {
    std::uint32_t end = span.end < span.start ? span.start : span.end;
    const std::uint32_t size = static_cast<std::uint32_t>(file.text().size());
    if (end > size) {
        end = size;
    }
    const std::uint32_t start = span.start > size ? size : span.start;

    return Range{
        .start = position_at(file, start),
        .end = position_at(file, end),
    };
}

std::uint32_t offset_at(const base::SourceFile& file, Position position) {
    const std::string_view text = file.text();

    std::uint32_t line = 0;
    std::size_t offset = 0;
    while (line < position.line && offset < text.size()) {
        const std::size_t newline = text.find('\n', offset);
        if (newline == std::string_view::npos) {
            return static_cast<std::uint32_t>(text.size());
        }
        offset = newline + 1;
        ++line;
    }

    if (line != position.line) {
        return static_cast<std::uint32_t>(text.size());
    }

    std::uint32_t character = 0;
    std::size_t index = offset;
    while (index < text.size() && text[index] != '\n' && character < position.character) {
        const auto lead = static_cast<unsigned char>(text[index]);
        const std::size_t length = base::utf8_sequence_length(lead);
        if (length == 0 || index + length > text.size()) {
            ++index;
            ++character;
            continue;
        }
        character += lead >= 0xF0U ? 2U : 1U;
        index += length;
    }

    return static_cast<std::uint32_t>(index);
}

}
