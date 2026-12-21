#include "diagnostics.hpp"

#include <algorithm>
#include <format>
#include <utility>

namespace mosaic::base {

std::string_view severity_name(Severity severity) {
    switch (severity) {
    case Severity::Error:
        return "error";
    case Severity::Warning:
        return "warning";
    case Severity::Note:
        return "note";
    }
    return "error";
}

void Diagnostics::error(
    std::string_view code,
    FileId file,
    Span span,
    std::string message,
    std::optional<Fix> fix
) {
    items_.push_back(
        Diagnostic{
            .severity = Severity::Error,
            .code = code,
            .file = file,
            .span = span,
            .message = std::move(message),
            .fix = std::move(fix),
        }
    );
    ++error_count_;
}

void Diagnostics::append(const Diagnostic& diagnostic) {
    items_.push_back(diagnostic);
    if (diagnostic.severity == Severity::Error) {
        ++error_count_;
    }
}

void Diagnostics::warning(std::string_view code, FileId file, Span span, std::string message) {
    items_.push_back(
        Diagnostic{
            .severity = Severity::Warning,
            .code = code,
            .file = file,
            .span = span,
            .message = std::move(message),
            .fix = std::nullopt,
        }
    );
}

void Diagnostics::note(std::string_view code, FileId file, Span span, std::string message) {
    items_.push_back(
        Diagnostic{
            .severity = Severity::Note,
            .code = code,
            .file = file,
            .span = span,
            .message = std::move(message),
            .fix = std::nullopt,
        }
    );
}

std::string render(const Diagnostic& diagnostic, const SourceMap& sources) {
    const SourceFile& file = sources.file(diagnostic.file);
    const LineColumn where = file.line_column(diagnostic.span.start);
    const std::string_view line = file.line_text(where.line);

    const std::string line_label = std::to_string(where.line);
    const std::string gutter(line_label.size(), ' ');

    const auto available = line.size() >= where.byte_column - 1
        ? line.size() - (where.byte_column - 1)
        : std::size_t{0};
    const auto underline =
        std::clamp<std::size_t>(diagnostic.span.length(), 1, std::max<std::size_t>(available, 1));

    return std::format(
        "{}[{}]: {}\n"
        "{} --> {}:{}:{}\n"
        "{} |\n"
        "{} | {}\n"
        "{} | {}{}\n",
        severity_name(diagnostic.severity),
        diagnostic.code,
        diagnostic.message,
        gutter,
        file.path(),
        where.line,
        where.byte_column,
        gutter,
        line_label,
        line,
        gutter,
        std::string(where.byte_column - 1, ' '),
        std::string(underline, '^')
    );
}

}
