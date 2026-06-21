#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lsp/protocol/position.hpp"
#include "run/pipeline.hpp"

namespace mosaic::lsp {

struct Location {
    std::string uri;
    Range range;
};

struct TextEdit {
    Range range;
    std::string new_text;
};

struct TextDocumentEdit {
    std::string uri;
    std::vector<TextEdit> edits;
};

struct WorkspaceEdit {
    std::vector<TextDocumentEdit> documents;
};

struct DocumentHighlight {
    Range range;
    std::int64_t kind = 1;
};

[[nodiscard]] std::vector<DocumentHighlight> highlights(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position
);

[[nodiscard]] std::vector<Location> references(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position,
    bool include_declaration
);

[[nodiscard]] std::optional<WorkspaceEdit> rename(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position,
    std::string_view new_name
);

}
