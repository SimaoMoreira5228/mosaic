#include "lsp/diagnostics.hpp"

#include <filesystem>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "diagnostics.hpp"
#include "lsp/uri.hpp"
#include "pipeline.hpp"
#include "project/resolve.hpp"
#include "source_map.hpp"
#include "utf8.hpp"

namespace mosaic::lsp {

namespace {

std::string canonical_path(std::string_view path) {
    std::error_code error;
    const std::filesystem::path canonical =
        std::filesystem::weakly_canonical(std::filesystem::path(std::string(path)), error);
    return error ? std::string(path) : canonical.string();
}

Json make_position(const base::SourceFile& file, std::uint32_t offset) {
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

    Json position = Json::object();
    position.set("line", Json::integer(static_cast<std::int64_t>(where.line - 1)));
    position.set("character", Json::integer(static_cast<std::int64_t>(character)));
    return position;
}

Json make_range(const base::SourceFile& file, base::Span span) {
    std::uint32_t end = span.end < span.start ? span.start : span.end;
    const std::uint32_t size = static_cast<std::uint32_t>(file.text().size());
    if (end > size) {
        end = size;
    }
    const std::uint32_t start = span.start > size ? size : span.start;

    Json range = Json::object();
    range.set("start", make_position(file, start));
    range.set("end", make_position(file, end));
    return range;
}

std::int64_t severity_number(base::Severity severity) {
    switch (severity) {
    case base::Severity::Error:
        return 1;
    case base::Severity::Warning:
        return 2;
    case base::Severity::Note:
        return 3;
    }
    return 1;
}

Json make_diagnostic(const base::SourceFile& file, const base::Diagnostic& diagnostic) {
    Json item = Json::object();
    item.set("range", make_range(file, diagnostic.span));
    item.set("severity", Json::integer(severity_number(diagnostic.severity)));
    item.set("code", Json::string(std::string(diagnostic.code)));
    item.set("source", Json::string("mosaic"));
    item.set("message", Json::string(diagnostic.message));
    return item;
}

Json make_related(
    const base::SourceFile& file,
    const base::Diagnostic& diagnostic,
    std::string_view uri
) {
    Json location = Json::object();
    location.set("uri", Json::string(std::string(uri)));
    location.set("range", make_range(file, diagnostic.span));

    Json info = Json::object();
    info.set("location", std::move(location));
    info.set("message", Json::string(diagnostic.message));
    return info;
}

void add_item(std::vector<FileDiagnostics>& groups, std::string uri, Json item) {
    for (FileDiagnostics& group : groups) {
        if (group.uri == uri) {
            group.items.push(std::move(item));
            return;
        }
    }

    FileDiagnostics group;
    group.uri = std::move(uri);
    group.items = Json::array();
    group.items.push(std::move(item));
    groups.push_back(std::move(group));
}

std::vector<FileDiagnostics>
collect(const driver::Compilation& compilation, const std::vector<Document>& documents) {
    std::vector<FileDiagnostics> groups;
    if (compilation.set.files.empty()) {
        return groups;
    }

    std::unordered_map<std::string, std::string> open_paths;
    std::unordered_set<std::string> open_uris;
    open_paths.reserve(documents.size());
    open_uris.reserve(documents.size());
    for (const Document& document : documents) {
        open_paths[canonical_path(uri_to_path(document.uri))] = document.uri;
        open_uris.insert(document.uri);
    }

    const auto uri_of = [&compilation, &open_paths](base::FileId file) -> std::string {
        const std::string_view path = compilation.sources.file(file).path();
        const auto found = open_paths.find(canonical_path(path));
        if (found != open_paths.end()) {
            return found->second;
        }
        return path_to_uri(path);
    };

    const std::vector<base::Diagnostic>& diagnostics = compilation.diagnostics.all();
    for (std::size_t i = 0; i < diagnostics.size(); ++i) {
        const base::Diagnostic& diagnostic = diagnostics[i];
        const base::SourceFile& file = compilation.sources.file(diagnostic.file);
        const std::string uri = uri_of(diagnostic.file);

        if (diagnostic.severity == base::Severity::Note) {
            add_item(groups, uri, make_diagnostic(file, diagnostic));
            continue;
        }

        Json item = make_diagnostic(file, diagnostic);
        Json related = Json::array();

        std::size_t j = i + 1;
        while (j < diagnostics.size() && diagnostics[j].severity == base::Severity::Note) {
            const base::Diagnostic& note = diagnostics[j];
            const base::SourceFile& note_file = compilation.sources.file(note.file);
            related.push(make_related(note_file, note, uri_of(note.file)));
            ++j;
        }
        if (!related.elements().empty()) {
            item.set("relatedInformation", std::move(related));
        }

        add_item(groups, uri, std::move(item));
        i = j - 1;
    }

    std::vector<FileDiagnostics> filtered;
    filtered.reserve(groups.size());
    for (FileDiagnostics& group : groups) {
        if (open_uris.contains(group.uri)) {
            filtered.push_back(std::move(group));
        }
    }
    return filtered;
}

}

std::string project_key(const Document& document) {
    const std::string path = uri_to_path(document.uri);
    const std::optional<std::filesystem::path> manifest =
        driver::find_project_manifest(std::filesystem::path(path));
    if (manifest) {
        return "project:" + manifest->string();
    }
    return "document:" + canonical_path(path);
}

DocumentAnalysis analyze_documents(const std::vector<Document>& documents) {
    DocumentAnalysis result;
    if (documents.empty()) {
        return result;
    }

    const std::string key = project_key(documents.front());
    for (std::size_t i = 1; i < documents.size(); ++i) {
        if (project_key(documents[i]) != key) {
            result.error = "documents from different projects must be analyzed separately";
            return result;
        }
    }

    for (const Document& document : documents) {
        if (!base::is_valid_utf8(document.text)) {
            result.error = "a document is not valid UTF-8";
            return result;
        }
    }

    std::vector<driver::SourceOverride> overrides;
    overrides.reserve(documents.size());
    for (const Document& document : documents) {
        overrides.push_back(
            driver::SourceOverride{.path = uri_to_path(document.uri), .text = document.text}
        );
    }

    driver::Compilation compilation;
    const std::string& first_path = overrides.front().path;
    const driver::ProjectCheck checked =
        driver::analyze_project(compilation, first_path, overrides);

    if (checked.status == driver::ProjectStatus::Failed) {
        result.error = checked.error;
        return result;
    }

    if (checked.status == driver::ProjectStatus::NoProject) {
        if (documents.size() != 1) {
            result.error = "out-of-project documents must be analyzed separately";
            return result;
        }
        if (!driver::analyze_text(compilation, first_path, documents.front().text)) {
            result.error = "the document is too large to analyze";
            return result;
        }
    }

    driver::check_ownership(compilation);
    result.files = collect(compilation, documents);
    return result;
}

}
