#include "c/analyze/c_analyze_sarif.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "diagnostics/diagnostics_json.hpp"

namespace mosaic::driver {

namespace {

constexpr std::string_view tool_name = "mosaic";
constexpr std::string_view tool_version = MOSAIC_VERSION;
constexpr std::string_view sarif_version = "2.1.0";
constexpr std::string_view sarif_schema = "https://json.schemastore.org/sarif-2.1.0.json";
constexpr std::string_view clang_rule = "CA000";

struct Rule {
    std::string_view id;
    std::string_view description;
};

constexpr Rule rules[] = {
    {clang_rule, "Clang parse or diagnostic finding"},
    {"CA100", "Allocated pointer is not released"},
    {"CA101", "Pointer is released more than once"},
    {"CA102", "Pointer is dereferenced after it is released"},
    {"CA200", "Contracted call result is ignored despite conditional status behavior"},
};

std::string_view sarif_level(c_analyze::DiagnosticSeverity severity) {
    switch (severity) {
    case c_analyze::DiagnosticSeverity::Warning:
        return "warning";
    case c_analyze::DiagnosticSeverity::Error:
    case c_analyze::DiagnosticSeverity::Fatal:
        return "error";
    case c_analyze::DiagnosticSeverity::Note:
    case c_analyze::DiagnosticSeverity::Remark:
        return "note";
    }
    return "note";
}

std::string_view sarif_level(c_analyze::FindingSeverity severity) {
    switch (severity) {
    case c_analyze::FindingSeverity::Warning:
        return "warning";
    case c_analyze::FindingSeverity::Error:
        return "error";
    }
    return "warning";
}

void append_rule(std::string& out, const Rule& rule, bool last) {
    out += "            {\n";
    out += "              \"id\": ";
    append_json_string(out, rule.id);
    out += ",\n";
    out += "              \"name\": ";
    append_json_string(out, rule.id);
    out += ",\n";
    out += "              \"shortDescription\": {\n";
    out += "                \"text\": ";
    append_json_string(out, rule.description);
    out += "\n";
    out += "              }\n";
    out += last ? "            }\n" : "            },\n";
}

void append_related_location(
    std::string& out,
    const c_analyze::SupportingLocation& location,
    std::size_t id
) {
    out += "            {\n";
    out += "              \"id\": ";
    out += std::to_string(id);
    out += ",\n";
    out += "              \"message\": {\n";
    out += "                \"text\": ";
    append_json_string(
        out,
        location.role + (location.detail.empty() ? "" : ": " + location.detail)
    );
    out += "\n";
    out += "              },\n";
    out += "              \"physicalLocation\": {\n";
    out += "                \"artifactLocation\": {\n";
    out += "                  \"uri\": ";
    append_json_string(out, location.file);
    out += "\n";
    out += "                },\n";
    out += "                \"region\": {\n";
    out += "                  \"startLine\": ";
    out += std::to_string(location.line == 0 ? 1 : location.line);
    out += ",\n";
    out += "                  \"startColumn\": ";
    out += std::to_string(location.column == 0 ? 1 : location.column);
    out += "\n";
    out += "                }\n";
    out += "              }\n";
    out += "            }";
}

void append_result(
    std::string& out,
    std::string_view rule,
    std::string_view level,
    std::string_view message,
    std::string_view file,
    std::uint32_t line,
    std::uint32_t column,
    const std::vector<c_analyze::SupportingLocation>* related = nullptr
) {
    out += "        {\n";
    out += "          \"ruleId\": ";
    append_json_string(out, rule);
    out += ",\n";
    out += "          \"level\": ";
    append_json_string(out, level);
    out += ",\n";
    out += "          \"message\": {\n";
    out += "            \"text\": ";
    append_json_string(out, message);
    out += "\n";
    out += "          },\n";
    out += "          \"locations\": [\n";
    out += "            {\n";
    out += "              \"physicalLocation\": {\n";
    out += "                \"artifactLocation\": {\n";
    out += "                  \"uri\": ";
    append_json_string(out, file);
    out += "\n";
    out += "                },\n";
    out += "                \"region\": {\n";
    out += "                  \"startLine\": ";
    out += std::to_string(line);
    out += ",\n";
    out += "                  \"startColumn\": ";
    out += std::to_string(column);
    out += "\n";
    out += "                }\n";
    out += "              }\n";
    out += "            }\n";
    out += "          ]";
    if (related != nullptr && !related->empty()) {
        out += ",\n";
        out += "          \"relatedLocations\": [\n";
        for (std::size_t index = 0; index < related->size(); ++index) {
            append_related_location(out, (*related)[index], index + 1);
            out += index + 1 == related->size() ? "\n" : ",\n";
        }
        out += "          ]\n";
    } else {
        out += "\n";
    }
    out += "        }";
}

std::string_view fallback_file(const c_analyze::Summary& summary, std::string_view file) {
    return file.empty() ? std::string_view(summary.path) : file;
}

}

std::string c_analyze_sarif(std::span<const c_analyze::Summary> summaries) {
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
    out += "          \"rules\": [\n";
    for (std::size_t index = 0; index < std::size(rules); ++index) {
        append_rule(out, rules[index], index + 1 == std::size(rules));
    }
    out += "          ]\n";
    out += "        }\n";
    out += "      },\n";
    out += "      \"results\": [";

    std::size_t written = 0;
    for (const c_analyze::Summary& summary : summaries) {
        for (const c_analyze::Diagnostic& diagnostic : summary.structured) {
            out += written == 0 ? "\n" : ",\n";
            append_result(
                out,
                clang_rule,
                sarif_level(diagnostic.severity),
                diagnostic.message,
                fallback_file(summary, diagnostic.file),
                diagnostic.line == 0 ? 1 : diagnostic.line,
                diagnostic.column == 0 ? 1 : diagnostic.column
            );
            ++written;
        }
        for (const c_analyze::Finding& finding : summary.findings) {
            out += written == 0 ? "\n" : ",\n";
            append_result(
                out,
                finding.code,
                sarif_level(finding.severity),
                finding.message,
                fallback_file(summary, finding.file),
                finding.line == 0 ? 1 : finding.line,
                finding.column == 0 ? 1 : finding.column,
                &finding.supporting_locations
            );
            ++written;
        }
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
