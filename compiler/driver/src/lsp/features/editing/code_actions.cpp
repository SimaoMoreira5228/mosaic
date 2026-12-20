#include "lsp/features/editing/code_actions.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "diagnostics.hpp"
#include "lsp/analysis/contracts.hpp"
#include "lsp/analysis/semantic.hpp"
#include "lsp/protocol/uri.hpp"

namespace mosaic::lsp {

namespace {

bool intersects(base::Span span, std::uint32_t start, std::uint32_t end) {
    return span.start <= end && span.end >= start;
}

}

std::vector<CodeAction> code_actions(
    const driver::Compilation& compilation,
    const std::vector<Document>& documents,
    std::string_view document_uri,
    Range range
) {
    std::vector<CodeAction> actions =
        contract_code_actions(compilation, documents, document_uri, range);

    const std::optional<UnitContext> context = find_unit(compilation, document_uri);
    if (!context) {
        return actions;
    }

    const base::SourceFile& file = compilation.sources.file(context->file);
    std::uint32_t start = offset_at(file, range.start);
    std::uint32_t end = offset_at(file, range.end);
    if (end < start) {
        std::swap(start, end);
    }

    for (const base::Diagnostic& diagnostic : compilation.diagnostics.all()) {
        if (!diagnostic.fix || diagnostic.file != context->file || diagnostic.fix->edits.empty()) {
            continue;
        }
        if (!intersects(diagnostic.span, start, end)) {
            continue;
        }

        CodeAction action{.title = diagnostic.fix->description, .edit = {}};
        for (const base::FixEdit& fix_edit : diagnostic.fix->edits) {
            const base::SourceFile& edit_file = compilation.sources.file(fix_edit.file);
            const std::string uri = path_to_uri(edit_file.path());

            auto document =
                std::ranges::find_if(action.edit.documents, [&](const TextDocumentEdit& candidate) {
                    return candidate.uri == uri;
                });
            if (document == action.edit.documents.end()) {
                action.edit.documents.push_back(TextDocumentEdit{.uri = uri, .edits = {}});
                document = std::prev(action.edit.documents.end());
            }

            document->edits.push_back(
                TextEdit{
                    .range = range_of(edit_file, fix_edit.span),
                    .new_text = fix_edit.text,
                }
            );
        }

        if (!action.edit.documents.empty()) {
            actions.push_back(std::move(action));
        }
    }

    return actions;
}

}
