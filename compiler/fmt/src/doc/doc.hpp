#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mosaic::fmt {

struct DocId {
    std::uint32_t value = 0;

    auto operator<=>(const DocId&) const = default;
};

enum class DocKind : std::uint8_t {
    Nil,
    Source,
    Literal,
    Concat,
    Group,
    Indent,
    Line,
    SoftLine,
    HardLine,
    LineStart,
    IfBreak,
    LineSuffix,
    BreakParent,
    SoftSpace,
};

struct DocNode {
    DocKind kind = DocKind::Nil;
    bool forced = false;
    bool multiline = false;
    std::uint32_t a = 0;
    std::uint32_t b = 0;
    std::uint32_t width = 0;
    std::uint32_t ref = 0;
};

inline constexpr std::uint32_t max_doc_width = 1U << 30;

class DocArena {
  public:
    explicit DocArena(std::string_view source);

    void reserve(std::size_t nodes);

    [[nodiscard]] DocId nil() const {
        return DocId{0};
    }

    [[nodiscard]] DocId line() const {
        return DocId{1};
    }

    [[nodiscard]] DocId soft_line() const {
        return DocId{2};
    }

    [[nodiscard]] DocId hard_line() const {
        return DocId{3};
    }

    [[nodiscard]] DocId line_start() const {
        return DocId{4};
    }

    [[nodiscard]] DocId break_parent() const {
        return DocId{5};
    }

    [[nodiscard]] DocId soft_space() const {
        return DocId{6};
    }

    DocId source(std::uint32_t start, std::uint32_t length);
    DocId literal(std::string_view text);
    DocId concat(std::span<const DocId> parts);
    DocId concat(std::initializer_list<DocId> parts);
    DocId group(DocId inner);
    DocId indent(DocId inner);
    DocId if_break(DocId broken, DocId flat);
    DocId if_break_of(DocId group, DocId broken, DocId flat);
    DocId line_suffix(DocId inner);

    [[nodiscard]] std::size_t mark() const {
        return scratch_.size();
    }

    void push(DocId part) {
        scratch_.push_back(part);
    }

    DocId concat_from(std::size_t mark);

    [[nodiscard]] const DocNode& node(DocId id) const {
        return nodes_[id.value];
    }

    [[nodiscard]] std::span<const DocId> children(const DocNode& node) const;
    [[nodiscard]] std::string_view text(const DocNode& node) const;

    [[nodiscard]] bool is_nil(DocId id) const {
        return id.value == 0;
    }

    [[nodiscard]] std::size_t size() const {
        return nodes_.size();
    }

  private:
    DocId add(DocNode node);

    std::string_view source_;
    std::string pool_;
    std::vector<DocNode> nodes_;
    std::vector<DocId> children_;
    std::vector<DocId> scratch_;
};

[[nodiscard]] std::uint32_t display_width(std::string_view text);

}
