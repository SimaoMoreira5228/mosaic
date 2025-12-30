#include "doc/doc.hpp"

#include <algorithm>

namespace mosaic::fmt {

namespace {

std::uint32_t saturating_add(std::uint32_t left, std::uint32_t right) {
    return std::min(max_doc_width, left + right);
}

std::uint32_t trailing_width(std::string_view text) {
    const std::size_t newline = text.rfind('\n');
    if (newline == std::string_view::npos) {
        return display_width(text);
    }
    return display_width(text.substr(newline + 1));
}

}

std::uint32_t display_width(std::string_view text) {
    std::uint32_t width = 0;
    for (const char c : text) {
        if ((static_cast<unsigned char>(c) & 0xC0U) != 0x80U) {
            ++width;
        }
    }
    return width;
}

DocArena::DocArena(std::string_view source) : source_(source) {
    add(DocNode{.kind = DocKind::Nil});
    add(DocNode{.kind = DocKind::Line, .width = 1});
    add(DocNode{.kind = DocKind::SoftLine});
    add(DocNode{.kind = DocKind::HardLine, .forced = true});
    add(DocNode{.kind = DocKind::LineStart, .forced = true});
    add(DocNode{.kind = DocKind::BreakParent, .forced = true});
    add(DocNode{.kind = DocKind::SoftSpace, .width = 1});
}

void DocArena::reserve(std::size_t nodes) {
    nodes_.reserve(nodes);
    children_.reserve(nodes);
    scratch_.reserve(256);
}

DocId DocArena::add(DocNode node) {
    const DocId id{static_cast<std::uint32_t>(nodes_.size())};
    nodes_.push_back(node);
    return id;
}

DocId DocArena::source(std::uint32_t start, std::uint32_t length) {
    if (length == 0) {
        return nil();
    }

    const std::string_view slice = source_.substr(start, length);
    const bool multiline = slice.find('\n') != std::string_view::npos;
    return add(
        DocNode{
            .kind = DocKind::Source,
            .multiline = multiline,
            .a = start,
            .b = length,
            .width = multiline ? trailing_width(slice) : display_width(slice),
        }
    );
}

DocId DocArena::literal(std::string_view text) {
    if (text.empty()) {
        return nil();
    }

    const auto start = static_cast<std::uint32_t>(pool_.size());
    pool_.append(text);
    return add(
        DocNode{
            .kind = DocKind::Literal,
            .a = start,
            .b = static_cast<std::uint32_t>(text.size()),
            .width = display_width(text),
        }
    );
}

DocId DocArena::concat_from(std::size_t mark) {
    const std::span<const DocId> parts = std::span<const DocId>(scratch_).subspan(mark);

    std::size_t kept = 0;
    DocId last = nil();
    for (const DocId part : parts) {
        if (!is_nil(part)) {
            ++kept;
            last = part;
        }
    }

    if (kept <= 1) {
        scratch_.resize(mark);
        return last;
    }

    const auto start = static_cast<std::uint32_t>(children_.size());
    bool forced = false;
    std::uint32_t width = 0;
    for (const DocId part : parts) {
        if (is_nil(part)) {
            continue;
        }

        children_.push_back(part);
        forced = forced || nodes_[part.value].forced;
        width = saturating_add(width, nodes_[part.value].width);
    }

    scratch_.resize(mark);
    return add(
        DocNode{
            .kind = DocKind::Concat,
            .forced = forced,
            .a = start,
            .b = static_cast<std::uint32_t>(children_.size()) - start,
            .width = width,
        }
    );
}

DocId DocArena::concat(std::span<const DocId> parts) {
    const std::size_t start = mark();
    for (const DocId part : parts) {
        push(part);
    }
    return concat_from(start);
}

DocId DocArena::concat(std::initializer_list<DocId> parts) {
    return concat(std::span<const DocId>(parts.begin(), parts.size()));
}

DocId DocArena::group(DocId inner) {
    if (is_nil(inner)) {
        return inner;
    }

    const DocNode child = nodes_[inner.value];
    return add(
        DocNode{
            .kind = DocKind::Group,
            .forced = child.forced,
            .a = inner.value,
            .width = child.width,
        }
    );
}

DocId DocArena::indent(DocId inner) {
    if (is_nil(inner)) {
        return inner;
    }

    const DocNode child = nodes_[inner.value];
    return add(
        DocNode{
            .kind = DocKind::Indent,
            .forced = child.forced,
            .a = inner.value,
            .width = child.width,
        }
    );
}

DocId DocArena::if_break(DocId broken, DocId flat) {
    const DocNode flat_node = nodes_[flat.value];
    return add(
        DocNode{
            .kind = DocKind::IfBreak,
            .forced = flat_node.forced,
            .a = broken.value,
            .b = flat.value,
            .width = flat_node.width,
        }
    );
}

DocId DocArena::if_break_of(DocId group, DocId broken, DocId flat) {
    const DocId id = if_break(broken, flat);
    nodes_[id.value].ref = group.value;
    return id;
}

DocId DocArena::line_suffix(DocId inner) {
    if (is_nil(inner)) {
        return inner;
    }
    return add(DocNode{.kind = DocKind::LineSuffix, .a = inner.value});
}

std::span<const DocId> DocArena::children(const DocNode& node) const {
    return std::span<const DocId>(children_).subspan(node.a, node.b);
}

std::string_view DocArena::text(const DocNode& node) const {
    if (node.kind == DocKind::Source) {
        return source_.substr(node.a, node.b);
    }
    return std::string_view(pool_).substr(node.a, node.b);
}

}
