#include "c/analyze/c_analyze_sarif.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "diagnostics/diagnostics_json.hpp"

namespace mosaic::driver {

namespace {

constexpr std::string_view tool_name = "mosaic";
constexpr std::string_view tool_version = "0.1.0";
constexpr std::string_view sarif_version = "2.1.0";
constexpr std::string_view sarif_schema = "https://json.schemastore.org/sarif-2.1.0.json";
constexpr std::string_view clang_rule = "CA000";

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

std::size_t result_count(std::span<const c_analyze::Summary> summaries) {
    std::size_t count = 0;
    for (const c_analyze::Summary& summary : summaries) {
        count += summary.structured.size();
    }
    return count;
}

void append_result(
    std::string& out,
    const c_analyze::Summary& summary,
    const c_analyze::Diagnostic& diagnostic
) {
    const std::string_view file = diagnostic.file.empty() ? summary.path : diagnostic.file;
    const std::uint32_t line = diagnostic.line == 0 ? 1 : diagnostic.line;
    const std::uint32_t column = diagnostic.column == 0 ? 1 : diagnostic.column;

    out += "        {\n";
    out += "          \"ruleId\": ";
    append_json_string(out, clang_rule);
    out += ",\n";
    out += "          \"level\": ";
    append_json_string(out, sarif_level(diagnostic.severity));
    out += ",\n";
    out += "          \"message\": {\n";
    out += "            \"text\": ";
    append_json_string(out, diagnostic.message);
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
    out += "          ]\n";
    out += "        }";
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

    if (result_count(summaries) == 0) {
        out += "          \"rules\": []\n";
    } else {
        out += "          \"rules\": [\n";
        out += "            {\n";
        out += "              \"id\": ";
        append_json_string(out, clang_rule);
        out += ",\n";
        out += "              \"name\": ";
        append_json_string(out, clang_rule);
        out += ",\n";
        out += "              \"shortDescription\": {\n";
        out += "                \"text\": \"Clang parse or diagnostic finding\"\n";
        out += "              }\n";
        out += "            }\n";
        out += "          ]\n";
    }

    out += "        }\n";
    out += "      },\n";
    out += "      \"results\": [";

    std::size_t written = 0;
    for (const c_analyze::Summary& summary : summaries) {
        for (const c_analyze::Diagnostic& diagnostic : summary.structured) {
            out += written == 0 ? "\n" : ",\n";
            append_result(out, summary, diagnostic);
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
