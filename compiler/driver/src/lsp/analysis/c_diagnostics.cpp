#include "lsp/analysis/c_diagnostics.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lsp/analysis/semantic.hpp"
#include "lsp/protocol/json.hpp"
#include "lsp/protocol/params.hpp"
#include "lsp/protocol/position.hpp"
#include "lsp/protocol/uri.hpp"
#include "project/deps/resolve.hpp"
#include "project/package/manifest.hpp"
#include "run/source_io.hpp"
#include "summary.hpp"

namespace mosaic::lsp {

namespace {

struct CSource {
    std::string path;
    std::string text;
    c_analyze::Options options;
};

bool is_c_path(const std::filesystem::path& path) {
    const std::string extension = path.extension().string();
    return extension == ".c" || extension == ".h";
}

std::string resolve_relative(const std::filesystem::path& root, std::string_view value) {
    std::filesystem::path path(value);
    if (!path.is_absolute()) {
        path = root / path;
    }
    std::error_code error;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(path, error);
    return (error ? path : canonical).string();
}

c_analyze::Options library_options(
    const driver::CLibrary& library,
    const driver::Manifest& manifest,
    const std::filesystem::path& source
) {
    c_analyze::Options options;
    options.standard = library.standard;
    options.defines = library.defines;
    for (const std::string& directory : library.include_dirs) {
        options.include_dirs.push_back(resolve_relative(manifest.root, directory));
    }
    options.include_dirs.push_back(manifest.root.string());
    const std::string parent = source.parent_path().string();
    if (!parent.empty() &&
        std::find(options.include_dirs.begin(), options.include_dirs.end(), parent) ==
            options.include_dirs.end()) {
        options.include_dirs.push_back(parent);
    }
    return options;
}

Position line_end_position(std::string_view text, std::uint32_t line, std::uint32_t character) {
    Position start;
    start.line = line > 0 ? line - 1 : 0;
    start.character = character > 0 ? character - 1 : 0;

    std::size_t offset = 0;
    for (std::uint32_t current = 1; current < line && offset < text.size(); ++current) {
        const std::size_t newline = text.find('\n', offset);
        if (newline == std::string_view::npos) {
            offset = text.size();
            break;
        }
        offset = newline + 1;
    }

    std::size_t line_end = text.find('\n', offset);
    if (line_end == std::string_view::npos) {
        line_end = text.size();
    }
    if (line_end > offset && text[line_end - 1] == '\r') {
        --line_end;
    }
    const std::size_t length = line_end >= offset ? line_end - offset : 0;

    Position end = start;
    if (start.character < length) {
        end.character = start.character + 1;
    } else {
        end.character = static_cast<std::uint32_t>(length);
    }
    return end;
}

Json make_range(std::string_view text, std::uint32_t line, std::uint32_t character) {
    const Position start{
        .line = line > 0 ? line - 1 : 0,
        .character = character > 0 ? character - 1 : 0,
    };
    Json range = Json::object();
    range.set("start", position_json(start));
    range.set("end", position_json(line_end_position(text, line, character)));
    return range;
}

std::int64_t lsp_severity(c_analyze::DiagnosticSeverity severity) {
    switch (severity) {
    case c_analyze::DiagnosticSeverity::Error:
    case c_analyze::DiagnosticSeverity::Fatal:
        return 1;
    case c_analyze::DiagnosticSeverity::Warning:
    case c_analyze::DiagnosticSeverity::Remark:
    case c_analyze::DiagnosticSeverity::Note:
        return 2;
    }
    return 2;
}

std::int64_t lsp_severity(c_analyze::FindingSeverity severity) {
    return severity == c_analyze::FindingSeverity::Error ? 1 : 2;
}

Json make_item(
    std::string_view text,
    std::uint32_t line,
    std::uint32_t character,
    std::int64_t severity,
    std::string code,
    std::string message,
    Json data
) {
    Json item = Json::object();
    item.set("range", make_range(text, line, character));
    item.set("severity", Json::integer(severity));
    item.set("code", Json::string(std::move(code)));
    item.set("source", Json::string("mosaic-c"));
    item.set("message", Json::string(std::move(message)));
    if (!data.is_null()) {
        item.set("data", std::move(data));
    }
    return item;
}

struct TargetFiles {
    std::map<std::string, std::string> texts;
    std::map<std::string, std::string> uris;
};

void add_group_item(std::vector<FileDiagnostics>& files, const std::string& uri, Json item) {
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

std::string uri_for_file(std::string_view file, const TargetFiles& targets) {
    const std::string key = canonical_path(file);
    const auto known = targets.uris.find(key);
    if (known != targets.uris.end()) {
        return known->second;
    }
    return path_to_uri(key);
}

std::string text_for_file(std::string_view file, const TargetFiles& targets) {
    const std::string key = canonical_path(file);
    const auto found = targets.texts.find(key);
    if (found != targets.texts.end()) {
        return found->second;
    }
    std::string contents;
    static_cast<void>(driver::read_file(key, contents));
    return contents;
}

}

void collect_c_diagnostics(
    const std::vector<Document>& documents,
    std::vector<FileDiagnostics>& files
) {
    if (documents.empty()) {
        return;
    }

    const std::string first_path = uri_to_path(documents.front().uri);
    const std::optional<std::filesystem::path> manifest_path =
        driver::find_project_manifest(std::filesystem::path(first_path));
    std::optional<driver::Manifest> manifest;
    if (manifest_path) {
        std::string error;
        manifest = driver::load_manifest(*manifest_path, error);
    }

    TargetFiles targets;
    std::map<std::string, const Document*> open;
    for (const Document& document : documents) {
        const std::filesystem::path path(uri_to_path(document.uri));
        if (!is_c_path(path)) {
            continue;
        }
        const std::string key = canonical_path(path.string());
        open[key] = &document;
        targets.texts[key] = document.text;
        targets.uris[key] = document.uri;
    }

    std::map<std::string, CSource> sources;
    if (manifest) {
        for (const driver::CLibrary& library : manifest->c_libraries) {
            for (const std::string& entry : library.sources) {
                std::filesystem::path path(entry);
                if (!path.is_absolute()) {
                    path = manifest->root / path;
                }
                std::error_code error;
                const std::filesystem::path canonical =
                    std::filesystem::weakly_canonical(path, error);
                const std::string key = (error ? path : canonical).string();
                if (!is_c_path(key)) {
                    continue;
                }
                const auto document = open.find(key);
                std::string text;
                if (document != open.end()) {
                    text = document->second->text;
                } else if (!driver::read_file(key, text)) {
                    continue;
                }
                CSource source;
                source.path = key;
                source.text = std::move(text);
                source.options = library_options(library, *manifest, key);
                targets.texts[key] = source.text;
                if (document != open.end()) {
                    targets.uris[key] = document->second->uri;
                } else {
                    targets.uris[key] = path_to_uri(key);
                }
                sources[key] = std::move(source);
            }
        }
    }

    for (const auto& [key, document] : open) {
        if (sources.contains(key)) {
            continue;
        }
        CSource source;
        source.path = key;
        source.text = document->text;
        if (manifest) {
            source.options.include_dirs.push_back(manifest->root.string());
        }
        const std::string parent = std::filesystem::path(key).parent_path().string();
        if (!parent.empty() &&
            std::find(
                source.options.include_dirs.begin(),
                source.options.include_dirs.end(),
                parent
            ) == source.options.include_dirs.end()) {
            source.options.include_dirs.push_back(parent);
        }
        sources[key] = std::move(source);
    }

    for (const auto& [source_path, source] : sources) {
        const c_analyze::Summary summary =
            c_analyze::summarize_source(source_path, source.text, source.options);
        if (!summary.error.empty() && summary.structured.empty() && summary.findings.empty()) {
            add_group_item(
                files,
                targets.uris[source_path],
                make_item(source.text, 1, 1, 1, "CA000", summary.error, Json::null())
            );
        }

        for (const c_analyze::Diagnostic& diagnostic : summary.structured) {
            const std::string file =
                diagnostic.file.empty() ? source_path : std::string(diagnostic.file);
            const std::string text = text_for_file(file, targets);
            Json data = Json::object();
            data.set("clangId", Json::string(diagnostic.id));
            add_group_item(
                files,
                uri_for_file(file, targets),
                make_item(
                    text,
                    diagnostic.line,
                    diagnostic.column,
                    lsp_severity(diagnostic.severity),
                    "CA000",
                    diagnostic.message,
                    std::move(data)
                )
            );
        }

        for (const c_analyze::Finding& finding : summary.findings) {
            const std::string file = finding.file.empty() ? source_path : std::string(finding.file);
            const std::string text = text_for_file(file, targets);
            Json data = Json::object();
            data.set("evidence", Json::string(c_analyze::evidence_class_name(finding.evidence)));
            data.set("function", Json::string(finding.function));
            add_group_item(
                files,
                uri_for_file(file, targets),
                make_item(
                    text,
                    finding.line,
                    finding.column,
                    lsp_severity(finding.severity),
                    finding.code,
                    finding.message,
                    std::move(data)
                )
            );
        }
    }
}

}
