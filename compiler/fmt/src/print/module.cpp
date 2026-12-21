#include "print/printer.hpp"

#include <utility>

namespace mosaic::fmt {

using front::TokenKind;

namespace {

enum class EntryKind : std::uint8_t {
    Declaration,
    Import,
    Item,
};

struct Entry {
    EntryKind kind = EntryKind::Item;
    std::uint32_t index = 0;
};

bool is_header(EntryKind kind) {
    return kind != EntryKind::Item;
}

}

Printer::Printer(
    const front::Ast& ast,
    std::string_view text,
    std::vector<front::Token> tokens,
    DocArena& arena
) :
    ast_(ast), arena_(arena), text_(text), cursor_(text, std::move(tokens), arena),
    space_(arena.literal(" ")), comma_(arena.literal(",")) {
}

bool Printer::failed() const {
    return cursor_.failed() || !cursor_.all_comments_consumed();
}

DocId Printer::space() {
    return space_;
}

DocId Printer::concat2(DocId first, DocId second) {
    return arena_.concat({first, second});
}

DocId Printer::print_path(front::List<base::Symbol> segments) {
    const std::size_t mark = arena_.mark();
    for (std::uint32_t i = 0; i < segments.count; ++i) {
        if (i > 0) {
            arena_.push(cursor_.take(TokenKind::Dot));
        }
        arena_.push(cursor_.take(TokenKind::Identifier));
    }
    return arena_.concat_from(mark);
}

DocId Printer::print_import(const front::Import& import) {
    const std::size_t mark = arena_.mark();
    if (import.is_pub) {
        arena_.push(cursor_.take(TokenKind::Pub));
        arena_.push(space());
    }
    arena_.push(cursor_.take(TokenKind::Import));
    arena_.push(space());

    if (import.is_c) {
        arena_.push(cursor_.take(TokenKind::Identifier));
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::String));
    } else {
        arena_.push(print_path(import.path));
    }

    if (import.with_source) {
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::Identifier));
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::String));
    }

    if (import.alias) {
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::As));
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::Identifier));
    }

    if (import.strip_prefix) {
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::Identifier));
        arena_.push(cursor_.take(TokenKind::LeftParen));
        arena_.push(cursor_.take(TokenKind::String));
        arena_.push(cursor_.take(TokenKind::RightParen));
    }

    arena_.push(cursor_.take(TokenKind::Semicolon));
    return arena_.concat_from(mark);
}

DocId Printer::print_separator(bool header_pair, bool blank) {
    if (header_pair && !blank) {
        return arena_.hard_line();
    }
    return concat2(arena_.hard_line(), arena_.hard_line());
}

DocId Printer::print_module() {
    const front::Module& module = ast_.module;
    const auto imports = ast_.imports[module.imports];
    const auto items = ast_.item_lists[module.items];

    std::vector<Entry> entries;
    entries.reserve(imports.size() + items.size() + 1);

    if (module.has_declaration) {
        entries.push_back(Entry{.kind = EntryKind::Declaration});
    }

    std::size_t next_import = 0;
    std::size_t next_item = 0;
    while (next_import < imports.size() || next_item < items.size()) {
        const bool take_import = next_item == items.size() ||
            (next_import < imports.size() &&
             imports[next_import].span.start < ast_.items[items[next_item]].span.start);

        if (take_import) {
            entries.push_back(
                Entry{
                    .kind = EntryKind::Import,
                    .index = static_cast<std::uint32_t>(next_import),
                }
            );
            ++next_import;
            continue;
        }

        entries.push_back(
            Entry{
                .kind = EntryKind::Item,
                .index = static_cast<std::uint32_t>(next_item),
            }
        );
        ++next_item;
    }

    const std::size_t mark = arena_.mark();
    EntryKind previous = EntryKind::Item;
    bool first = true;

    for (const Entry& entry : entries) {
        if (!first) {
            const bool pair = is_header(previous) && is_header(entry.kind);
            arena_.push(print_separator(pair, cursor_.blank_before()));
        }
        first = false;
        previous = entry.kind;

        switch (entry.kind) {
        case EntryKind::Declaration:
            arena_.push(print_attrs(module.attrs));
            arena_.push(cursor_.take(TokenKind::Module));
            arena_.push(space());
            arena_.push(print_path(module.path));
            arena_.push(cursor_.take(TokenKind::Semicolon));
            if (!ast_.attrs[module.post_attrs].empty()) {
                arena_.push(arena_.hard_line());
                arena_.push(print_module_attrs(module.post_attrs));
            }
            break;
        case EntryKind::Import:
            arena_.push(print_import(imports[entry.index]));
            break;
        case EntryKind::Item:
            arena_.push(print_item(items[entry.index]));
            break;
        }
    }

    const DocId comments = cursor_.dangling(!first, !first);
    arena_.push(comments);
    if (!first || !arena_.is_nil(comments)) {
        arena_.push(arena_.hard_line());
    }
    return arena_.concat_from(mark);
}

}
