#include "format.hpp"

#include <utility>
#include <vector>

#include "doc/doc.hpp"
#include "doc/layout.hpp"
#include "interner.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "print/printer.hpp"
#include "verify/tokens.hpp"

namespace mosaic::fmt {

std::string_view format_error_message(FormatError error) {
    switch (error) {
    case FormatError::ParseErrors:
        return "the file has syntax errors and was not formatted";
    case FormatError::TokenStreamChanged:
        return "internal error: formatting would change the token stream";
    case FormatError::Internal:
        return "internal error: the formatter lost track of the source";
    }
    return "unknown formatter error";
}

std::expected<std::string, FormatError>
format_source(base::FileId file, std::string_view text, base::Diagnostics& diagnostics) {
    base::Interner interner;
    const front::Ast ast = front::parse(file, text, interner, diagnostics);
    if (diagnostics.has_errors()) {
        return std::unexpected(FormatError::ParseErrors);
    }

    base::Diagnostics scratch;
    std::vector<front::Token> tokens = front::tokenize(file, text, scratch);

    DocArena arena(text);
    arena.reserve(tokens.size() * 4);

    Printer printer(ast, text, std::move(tokens), arena);
    const DocId root = printer.print_module();
    if (printer.failed()) {
        return std::unexpected(FormatError::Internal);
    }

    std::string formatted = layout(arena, root);
    if (!same_token_stream(text, formatted)) {
        return std::unexpected(FormatError::TokenStreamChanged);
    }
    return formatted;
}

}
