#include "diagnostics/diagnostics_json.hpp"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mosaic::driver {

void append_json_string(std::string& out, std::string_view text) {
    constexpr std::string_view hex = "0123456789abcdef";

    out += '"';
    for (const char raw : text) {
        const auto byte = static_cast<unsigned char>(raw);
        switch (byte) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (byte < 0x20) {
                out += "\\u00";
                out += hex[byte >> 4];
                out += hex[byte & 0xf];
            } else {
                out += static_cast<char>(byte);
            }
            break;
        }
    }
    out += '"';
}

namespace {

void append_position(
    std::string& out,
    std::string_view indent,
    std::string_view name,
    const base::LineColumn& position
) {
    out += indent;
    out += '"';
    out += name;
    out += "\": { \"line\": ";
    out += std::to_string(position.line);
    out += ", \"column\": ";
    out += std::to_string(position.byte_column);
    out += " }";
}

void append_edit(
    std::string& out,
    const base::FixEdit& edit,
    const base::SourceMap& sources,
    const std::string& indent
) {
    const base::SourceFile& file = sources.file(edit.file);
    const base::LineColumn start = file.line_column(edit.span.start);
    const base::LineColumn end = file.line_column(edit.span.end);
    const std::string inner = indent + "  ";

    out += indent;
    out += "{\n";

    out += inner;
    out += "\"file\": ";
    append_json_string(out, file.path());
    out += ",\n";

    out += inner;
    out += "\"byte_start\": ";
    out += std::to_string(edit.span.start);
    out += ",\n";

    out += inner;
    out += "\"byte_end\": ";
    out += std::to_string(edit.span.end);
    out += ",\n";

    append_position(out, inner, "start", start);
    out += ",\n";
    append_position(out, inner, "end", end);
    out += ",\n";

    out += inner;
    out += "\"text\": ";
    append_json_string(out, edit.text);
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
    const std::string entry = indent + "  ";
    const std::string fields = entry + "  ";

    out += indent;
    out += "\"fixes\": [\n";

    out += entry;
    out += "{\n";

    out += fields;
    out += "\"description\": ";
    append_json_string(out, fix.description);
    out += ",\n";

    out += fields;
    out += "\"edits\": [";
    if (fix.edits.empty()) {
        out += "]\n";
    } else {
        out += "\n";
        for (std::size_t i = 0; i < fix.edits.size(); ++i) {
            append_edit(out, fix.edits[i], sources, fields + "  ");
            out += i + 1 == fix.edits.size() ? "\n" : ",\n";
        }
        out += fields;
        out += "]\n";
    }

    out += entry;
    out += "}\n";

    out += indent;
    out += "]";
}

void write_diagnostic(
    std::string& out,
    const base::Diagnostic& diagnostic,
    const base::SourceMap& sources,
    const std::string& indent,
    std::span<const base::Diagnostic> notes
) {
    const base::SourceFile& file = sources.file(diagnostic.file);
    const base::LineColumn start = file.line_column(diagnostic.span.start);
    const base::LineColumn end = file.line_column(diagnostic.span.end);
    const std::string inner = indent + "  ";

    out += indent;
    out += "{\n";

    out += inner;
    out += "\"file\": ";
    append_json_string(out, file.path());
    out += ",\n";

    out += inner;
    out += "\"byte_start\": ";
    out += std::to_string(diagnostic.span.start);
    out += ",\n";

    out += inner;
    out += "\"byte_end\": ";
    out += std::to_string(diagnostic.span.end);
    out += ",\n";

    append_position(out, inner, "start", start);
    out += ",\n";
    append_position(out, inner, "end", end);
    out += ",\n";

    out += inner;
    out += "\"severity\": ";
    append_json_string(out, base::severity_name(diagnostic.severity));
    out += ",\n";

    out += inner;
    out += "\"code\": ";
    append_json_string(out, diagnostic.code);
    out += ",\n";

    out += inner;
    out += "\"message\": ";
    append_json_string(out, diagnostic.message);
    out += ",\n";

    if (diagnostic.fix) {
        append_fix(out, *diagnostic.fix, sources, inner);
        out += ",\n";
    }

    out += inner;
    out += "\"notes\": [";
    if (notes.empty()) {
        out += "]\n";
    } else {
        out += "\n";
        for (std::size_t i = 0; i < notes.size(); ++i) {
            write_diagnostic(out, notes[i], sources, inner + "  ", {});
            out += i + 1 == notes.size() ? "\n" : ",\n";
        }
        out += inner;
        out += "]\n";
    }

    out += indent;
    out += '}';
}

}

std::string diagnostics_json(const base::Diagnostics& diagnostics, const base::SourceMap& sources) {
    const std::vector<base::Diagnostic>& all = diagnostics.all();
    std::string out = "{\n  \"diagnostics\": [";

    std::size_t index = 0;
    bool first = true;
    while (index < all.size()) {
        if (!first) {
            out += ',';
        }
        out += '\n';

        if (all[index].severity == base::Severity::Note) {
            write_diagnostic(out, all[index], sources, "    ", {});
            ++index;
        } else {
            std::size_t end = index + 1;
            while (end < all.size() && all[end].severity == base::Severity::Note) {
                ++end;
            }
            write_diagnostic(
                out,
                all[index],
                sources,
                "    ",
                std::span<const base::Diagnostic>(all).subspan(index + 1, end - index - 1)
            );
            index = end;
        }
        first = false;
    }

    std::size_t warnings = 0;
    for (const base::Diagnostic& diagnostic : all) {
        if (diagnostic.severity == base::Severity::Warning) {
            ++warnings;
        }
    }

    out += first ? "]" : "\n  ]";
    out += ",\n  \"errors\": ";
    out += std::to_string(diagnostics.error_count());
    out += ",\n  \"warnings\": ";
    out += std::to_string(warnings);
    out += "\n}\n";
    return out;
}

}
