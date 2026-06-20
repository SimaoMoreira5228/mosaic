#include "diagnostics/diagnostics_sarif.hpp"

#include <algorithm>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "diagnostics/diagnostics_json.hpp"

namespace mosaic::driver {

namespace {

// Kept in sync with project(mosaic VERSION ...) in the top-level CMakeLists.txt.
constexpr std::string_view tool_name = "mosaic";
constexpr std::string_view tool_version = "0.1.0";
constexpr std::string_view sarif_version = "2.1.0";
constexpr std::string_view sarif_schema = "https://json.schemastore.org/sarif-2.1.0.json";

std::string_view sarif_level(base::Severity severity) {
    switch (severity) {
    case base::Severity::Error:
        return "error";
    case base::Severity::Warning:
        return "warning";
    case base::Severity::Note:
        return "note";
    }
    return "note";
}

void append_region(
    std::string& out,
    const std::string& indent,
    const base::SourceFile& file,
    base::Span span,
    std::string_view name = "region"
) {
    const base::LineColumn start = file.line_column(span.start);
    const base::LineColumn end = file.line_column(span.end);
    const std::string inner = indent + "  ";

    out += indent;
    out += '"';
    out += name;
    out += "\": {\n";

    out += inner;
    out += "\"startLine\": ";
    out += std::to_string(start.line);
    out += ",\n";

    out += inner;
    out += "\"startColumn\": ";
    out += std::to_string(start.byte_column);
    out += ",\n";

    out += inner;
    out += "\"endLine\": ";
    out += std::to_string(end.line);
    out += ",\n";

    out += inner;
    out += "\"endColumn\": ";
    out += std::to_string(end.byte_column);
    out += "\n";

    out += indent;
    out += '}';
}

void append_physical_location(
    std::string& out,
    const std::string& indent,
    const base::SourceFile& file,
    base::Span span
) {
    const std::string inner = indent + "  ";
    const std::string location = inner + "  ";

    out += indent;
    out += "\"physicalLocation\": {\n";

    out += inner;
    out += "\"artifactLocation\": {\n";

    out += location;
    out += "\"uri\": ";
    append_json_string(out, file.path());
    out += "\n";

    out += inner;
    out += "},\n";

    append_region(out, inner, file, span);
    out += "\n";

    out += indent;
    out += '}';
}

void append_related_location(
    std::string& out,
    const std::string& indent,
    const base::Diagnostic& note,
    const base::SourceMap& sources,
    std::size_t id
) {
    const base::SourceFile& file = sources.file(note.file);
    const std::string inner = indent + "  ";

    out += indent;
    out += "{\n";

    out += inner;
    out += "\"id\": ";
    out += std::to_string(id);
    out += ",\n";

    out += inner;
    out += "\"message\": {\n";

    out += inner;
    out += "  \"text\": ";
    append_json_string(out, note.message);
    out += "\n";

    out += inner;
    out += "},\n";

    append_physical_location(out, inner, file, note.span);
    out += "\n";

    out += indent;
    out += '}';
}

void append_fix(
    std::string& out,
    const base::Fix& fix,
    const base::SourceMap& sources,
    const std::string& indent
) {
    const std::string inner = indent + "  ";
    const std::string change = inner + "  ";
    const std::string replacement = change + "  ";

    out += indent;
    out += "\"fixes\": [\n";

    out += inner;
    out += "{\n";

    out += inner;
    out += "  \"description\": {\n";
    out += inner;
    out += "    \"text\": ";
    append_json_string(out, fix.description);
    out += "\n";
    out += inner;
    out += "  },\n";

    out += inner;
    out += "  \"artifactChanges\": [\n";

    std::size_t written = 0;
    for (std::size_t i = 0; i < fix.edits.size(); ++i) {
        const auto duplicate = std::ranges::find_if(
            fix.edits.begin(),
            fix.edits.begin() + static_cast<std::ptrdiff_t>(i),
            [&](const base::FixEdit& earlier) {
                return earlier.file == fix.edits[i].file;
            }
        );
        if (duplicate != fix.edits.begin() + static_cast<std::ptrdiff_t>(i)) {
            continue;
        }

        const base::SourceFile& file = sources.file(fix.edits[i].file);
        if (written > 0) {
            out += ",\n";
        }
        ++written;

        out += change;
        out += "{\n";

        out += change;
        out += "  \"artifactLocation\": {\n";
        out += change;
        out += "    \"uri\": ";
        append_json_string(out, file.path());
        out += "\n";
        out += change;
        out += "  },\n";

        out += change;
        out += "  \"replacements\": [\n";

        std::size_t replacements = 0;
        for (const base::FixEdit& edit : fix.edits) {
            if (edit.file != fix.edits[i].file) {
                continue;
            }
            if (replacements > 0) {
                out += ",\n";
            }
            ++replacements;

            out += replacement;
            out += "{\n";

            append_region(out, replacement + "  ", file, edit.span, "deletedRegion");
            out += ",\n";

            out += replacement;
            out += "  \"insertedContent\": {\n";
            out += replacement;
            out += "    \"text\": ";
            append_json_string(out, edit.text);
            out += "\n";
            out += replacement;
            out += "  }\n";

            out += replacement;
            out += '}';
        }

        out += "\n";
        out += change;
        out += "  ]\n";

        out += change;
        out += '}';
    }

    out += "\n";
    out += inner;
    out += "  ]\n";

    out += inner;
    out += "}\n";

    out += indent;
    out += "]";
}

void write_result(
    std::string& out,
    const base::Diagnostic& diagnostic,
    const base::SourceMap& sources,
    std::size_t rule_index,
    const std::string& indent,
    std::span<const base::Diagnostic> notes
) {
    const base::SourceFile& file = sources.file(diagnostic.file);
    const std::string inner = indent + "  ";

    out += indent;
    out += "{\n";

    out += inner;
    out += "\"ruleId\": ";
    append_json_string(out, diagnostic.code);
    out += ",\n";

    out += inner;
    out += "\"ruleIndex\": ";
    out += std::to_string(rule_index);
    out += ",\n";

    out += inner;
    out += "\"level\": ";
    append_json_string(out, sarif_level(diagnostic.severity));
    out += ",\n";

    out += inner;
    out += "\"message\": {\n";

    out += inner;
    out += "  \"text\": ";
    append_json_string(out, diagnostic.message);
    out += "\n";

    out += inner;
    out += "},\n";

    out += inner;
    out += "\"locations\": [\n";

    out += inner;
    out += "  {\n";
    append_physical_location(out, inner + "    ", file, diagnostic.span);
    out += "\n";
    out += inner;
    out += "  }\n";

    out += inner;
    out += "]";

    if (diagnostic.fix) {
        out += ",\n";
        append_fix(out, *diagnostic.fix, sources, inner);
    }

    if (!notes.empty()) {
        out += ",\n";
        out += inner;
        out += "\"relatedLocations\": [\n";

        for (std::size_t i = 0; i < notes.size(); ++i) {
            append_related_location(out, inner + "  ", notes[i], sources, i + 1);
            out += i + 1 == notes.size() ? "\n" : ",\n";
        }

        out += inner;
        out += "]\n";
    } else {
        out += "\n";
    }

    out += indent;
    out += '}';
}

}

std::string
diagnostics_sarif(const base::Diagnostics& diagnostics, const base::SourceMap& sources) {
    const std::vector<base::Diagnostic>& all = diagnostics.all();

    std::vector<std::string_view> rule_ids;
    for (const base::Diagnostic& diagnostic : all) {
        if (diagnostic.severity == base::Severity::Note) {
            continue;
        }
        if (std::ranges::find(rule_ids, diagnostic.code) == rule_ids.end()) {
            rule_ids.push_back(diagnostic.code);
        }
    }

    std::string out = "{\n";
    out += "  \"$schema\": ";
    append_json_string(out, sarif_schema);
    out += ",\n";
    out += "  \"version\": ";
    append_json_string(out, sarif_version);
    out += ",\n";
    out += "  \"runs\": [\n";
    out += "    {\n";
    out += "      \"tool\": {\n";
    out += "        \"driver\": {\n";
    out += "          \"name\": ";
    append_json_string(out, tool_name);
    out += ",\n";
    out += "          \"version\": ";
    append_json_string(out, tool_version);
    out += ",\n";
    out += "          \"rules\": [";

    if (rule_ids.empty()) {
        out += "]\n";
    } else {
        out += "\n";
        for (std::size_t i = 0; i < rule_ids.size(); ++i) {
            out += "            {\n";
            out += "              \"id\": ";
            append_json_string(out, rule_ids[i]);
            out += ",\n";
            out += "              \"name\": ";
            append_json_string(out, rule_ids[i]);
            out += "\n";
            out += "            }";
            out += i + 1 == rule_ids.size() ? "\n" : ",\n";
        }
        out += "          ]\n";
    }

    out += "        }\n";
    out += "      },\n";
    out += "      \"results\": [";

    std::size_t index = 0;
    std::size_t written = 0;
    while (index < all.size()) {
        if (all[index].severity == base::Severity::Note) {
            // A leading note has no result to attach to.
            ++index;
            continue;
        }

        std::size_t end = index + 1;
        while (end < all.size() && all[end].severity == base::Severity::Note) {
            ++end;
        }

        const auto rule = std::ranges::find(rule_ids, all[index].code);
        const auto rule_index = static_cast<std::size_t>(rule - rule_ids.begin());

        out += written == 0 ? "\n" : ",\n";
        write_result(
            out,
            all[index],
            sources,
            rule_index,
            "        ",
            std::span<const base::Diagnostic>(all).subspan(index + 1, end - index - 1)
        );
        index = end;
        ++written;
    }

    if (written > 0) {
        out += "\n      ";
    }
    out += "]\n";
    out += "    }\n";
    out += "  ]\n";
    out += "}\n";
    return out;
}

}
