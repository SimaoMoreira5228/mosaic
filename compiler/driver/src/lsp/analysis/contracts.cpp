#include "lsp/analysis/contracts.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "contract.hpp"
#include "lsp/protocol/params.hpp"
#include "lsp/protocol/position.hpp"
#include "lsp/protocol/uri.hpp"
#include "source_map.hpp"
#include "span.hpp"

namespace mosaic::lsp {

namespace {

ContractHooks hooks{};

bool is_contract_path(std::string_view path) {
    return std::filesystem::path(path).extension() == ".mosc";
}

bool is_identifier_character(char character) {
    const auto byte = static_cast<unsigned char>(character);
    return std::isalnum(byte) != 0 || character == '_';
}

std::int64_t severity_number(c_contract::Diagnostic::Severity severity) {
    switch (severity) {
    case c_contract::Diagnostic::Severity::Error:
        return 1;
    case c_contract::Diagnostic::Severity::Warning:
        return 2;
    case c_contract::Diagnostic::Severity::Note:
        return 3;
    }
    return 1;
}

Json make_contract_diagnostic(
    const base::SourceFile& file,
    std::uint32_t offset,
    std::uint32_t length,
    std::int64_t severity,
    std::string code,
    std::string message,
    Json data = Json::null()
) {
    const std::uint32_t size = static_cast<std::uint32_t>(file.text().size());
    const std::uint32_t start = std::min(offset, size);
    const std::uint32_t end = std::min(start + std::max<std::uint32_t>(length, 1), size);
    Json item = Json::object();
    item.set("range", range_json(range_of(file, base::Span{.start = start, .end = end})));
    item.set("severity", Json::integer(severity));
    item.set("code", Json::string(std::move(code)));
    item.set("source", Json::string("mosaic-contract"));
    item.set("message", Json::string(std::move(message)));
    if (!data.is_null()) {
        item.set("data", std::move(data));
    }
    return item;
}

void add_item(std::vector<FileDiagnostics>& files, const std::string& uri, Json item) {
    for (FileDiagnostics& group : files) {
        if (group.uri == uri) {
            group.items.push(std::move(item));
            return;
        }
    }
    FileDiagnostics group;
    group.uri = uri;
    group.items = Json::array();
    group.items.push(std::move(item));
    files.push_back(std::move(group));
}

std::size_t skip_string(std::string_view text, std::size_t offset) {
    bool escaped = false;
    for (std::size_t index = offset + 1; index < text.size(); ++index) {
        const char character = text[index];
        if (escaped) {
            escaped = false;
            continue;
        }
        if (character == '\\') {
            escaped = true;
            continue;
        }
        if (character == '"') {
            return index + 1;
        }
    }
    return text.size();
}

std::size_t skip_comment(std::string_view text, std::size_t offset) {
    if (offset + 1 >= text.size() || text[offset] != '/') {
        return offset;
    }
    if (text[offset + 1] == '/') {
        const std::size_t newline = text.find('\n', offset + 2);
        return newline == std::string_view::npos ? text.size() : newline + 1;
    }
    if (text[offset + 1] == '*') {
        const std::size_t end = text.find("*/", offset + 2);
        return end == std::string_view::npos ? text.size() : end + 2;
    }
    return offset;
}

std::size_t block_end(std::string_view text, std::size_t contract_offset) {
    const std::size_t open = text.find('{', contract_offset);
    if (open == std::string_view::npos) {
        return text.size();
    }
    int depth = 0;
    for (std::size_t index = open; index < text.size();) {
        const char character = text[index];
        if (character == '"') {
            index = skip_string(text, index);
            continue;
        }
        if (character == '/' && index + 1 < text.size() &&
            (text[index + 1] == '/' || text[index + 1] == '*')) {
            index = skip_comment(text, index);
            continue;
        }
        if (character == '{') {
            ++depth;
        } else if (character == '}') {
            --depth;
            if (depth == 0) {
                return index + 1;
            }
        }
        ++index;
    }
    return text.size();
}

struct ProvenanceEdit {
    std::uint32_t start = 0;
    std::uint32_t end = 0;
    std::string replacement;
    bool insertion = false;
};

std::optional<ProvenanceEdit>
reviewed_edit(std::string_view text, std::size_t contract_offset, std::size_t contract_end) {
    const std::size_t limit = std::min(contract_end, text.size());
    for (std::size_t index = contract_offset; index < limit;) {
        const char character = text[index];
        if (character == '"') {
            index = skip_string(text, index);
            continue;
        }
        if (character == '/' && index + 1 < limit &&
            (text[index + 1] == '/' || text[index + 1] == '*')) {
            index = skip_comment(text, index);
            continue;
        }
        if (text.substr(index, 10) == "provenance" &&
            (index == 0 || !is_identifier_character(text[index - 1])) &&
            (index + 10 >= limit || !is_identifier_character(text[index + 10]))) {
            std::size_t cursor = index + 10;
            while (cursor < limit && std::isspace(static_cast<unsigned char>(text[cursor]))) {
                ++cursor;
            }
            const std::size_t value_start = cursor;
            while (cursor < limit && is_identifier_character(text[cursor])) {
                ++cursor;
            }
            const std::string_view value = text.substr(value_start, cursor - value_start);
            const std::size_t semi = text.find(';', cursor);
            if (value == "reviewed") {
                return std::nullopt;
            }
            if (value == "inferred" && semi != std::string_view::npos && semi < limit) {
                return ProvenanceEdit{
                    .start = static_cast<std::uint32_t>(index),
                    .end = static_cast<std::uint32_t>(semi + 1),
                    .replacement = "provenance reviewed;",
                    .insertion = false,
                };
            }
        }
        ++index;
    }

    const std::size_t open = text.find('{', contract_offset);
    if (open == std::string_view::npos || open >= limit) {
        return std::nullopt;
    }
    const std::size_t newline = text.find('\n', open);
    if (newline == std::string_view::npos || newline >= limit) {
        return ProvenanceEdit{
            .start = static_cast<std::uint32_t>(open + 1),
            .end = static_cast<std::uint32_t>(open + 1),
            .replacement = " provenance reviewed;",
            .insertion = true,
        };
    }
    std::size_t line_start = newline + 1;
    std::size_t cursor = line_start;
    while (cursor < limit && (text[cursor] == ' ' || text[cursor] == '\t')) {
        ++cursor;
    }
    const std::string_view indent = text.substr(line_start, cursor - line_start);
    return ProvenanceEdit{
        .start = static_cast<std::uint32_t>(line_start),
        .end = static_cast<std::uint32_t>(line_start),
        .replacement = std::string(indent) + "provenance reviewed;\n",
        .insertion = true,
    };
}

}

bool is_contract_document(const Document& document) {
    return is_contract_path(uri_to_path(document.uri));
}

void install_contract_hooks(ContractHooks hooks_value) {
    hooks = hooks_value;
}

void append_contract_diagnostics(
    const driver::Compilation& compilation,
    const std::vector<Document>& documents,
    std::vector<FileDiagnostics>& files
) {
    for (const Document& document : documents) {
        if (!is_contract_document(document)) {
            continue;
        }
        const std::string path = uri_to_path(document.uri);
        const base::SourceFile file(path, document.text);
        const c_contract::ContractSet set = c_contract::resolve_contracts(
            {c_contract::SourceText{.path = path, .text = document.text}}
        );
        for (const c_contract::Diagnostic& diagnostic : set.diagnostics) {
            Json data = Json::object();
            data.set("contract_code", Json::string(diagnostic.code));
            add_item(
                files,
                document.uri,
                make_contract_diagnostic(
                    file,
                    diagnostic.offset,
                    diagnostic.length,
                    severity_number(diagnostic.severity),
                    diagnostic.code,
                    diagnostic.message,
                    std::move(data)
                )
            );
        }
        for (const c_contract::LoadedContract& loaded : set.contracts) {
            const c_contract::Contract& contract = loaded.contract;
            if (contract.provenance != c_contract::Provenance::Inferred) {
                continue;
            }
            Json data = Json::object();
            data.set("contract", Json::string(contract.name));
            data.set("provenance", Json::string("inferred"));
            data.set("contracted_safe", Json::boolean(false));
            data.set("hash", Json::string(loaded.hash));
            add_item(
                files,
                document.uri,
                make_contract_diagnostic(
                    file,
                    contract.offset,
                    contract.length,
                    2,
                    "W-CONTRACT-UNREVIEWED",
                    "contract `" + contract.name +
                        "` is inferred and not contracted-safe; mark it reviewed",
                    std::move(data)
                )
            );
        }
    }
    if (hooks.diagnostics != nullptr) {
        hooks.diagnostics(compilation, documents, files);
    }
}

std::vector<CodeAction> contract_code_actions(
    const driver::Compilation& compilation,
    const std::vector<Document>& documents,
    std::string_view document_uri,
    Range range
) {
    std::vector<CodeAction> actions;
    if (hooks.code_actions != nullptr) {
        actions = hooks.code_actions(compilation, documents, document_uri, range);
    }

    const auto document = std::ranges::find_if(documents, [&](const Document& candidate) {
        return candidate.uri == document_uri;
    });
    if (document == documents.end() || !is_contract_document(*document)) {
        return actions;
    }

    const std::string path = uri_to_path(document->uri);
    const base::SourceFile file(path, document->text);
    const std::uint32_t start = offset_at(file, range.start);
    const std::uint32_t end = offset_at(file, range.end);
    const std::uint32_t low = std::min(start, end);
    const std::uint32_t high = std::max(start, end);
    const c_contract::ContractSet set = c_contract::resolve_contracts(
        {c_contract::SourceText{.path = path, .text = document->text}}
    );
    for (const c_contract::LoadedContract& loaded : set.contracts) {
        const c_contract::Contract& contract = loaded.contract;
        if (contract.provenance != c_contract::Provenance::Inferred) {
            continue;
        }
        const std::size_t block_end_offset = block_end(document->text, contract.offset);
        if (high < contract.offset || low > block_end_offset) {
            continue;
        }
        const std::optional<ProvenanceEdit> edit =
            reviewed_edit(document->text, contract.offset, block_end_offset);
        if (!edit) {
            continue;
        }
        CodeAction action{
            .title = "Mark contract `" + contract.name + "` as reviewed",
            .edit = {},
        };
        action.edit.documents.push_back(
            TextDocumentEdit{
                .uri = document->uri,
                .edits = {TextEdit{
                    .range = range_of(file, base::Span{.start = edit->start, .end = edit->end}),
                    .new_text = edit->replacement,
                }},
            }
        );
        actions.push_back(std::move(action));
    }
    return actions;
}

}
