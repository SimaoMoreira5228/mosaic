#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "source_map.hpp"
#include "span.hpp"

namespace mosaic::base {

enum class Severity : std::uint8_t {
    Error,
    Warning,
    Note,
};

struct FixEdit {
    FileId file;
    Span span;
    std::string text;
};

struct Fix {
    std::string description;
    std::vector<FixEdit> edits;
};

struct Diagnostic {
    Severity severity = Severity::Error;
    std::string_view code;
    FileId file;
    Span span;
    std::string message;
    std::optional<Fix> fix;
};

class Diagnostics {
  public:
    void error(
        std::string_view code,
        FileId file,
        Span span,
        std::string message,
        std::optional<Fix> fix = std::nullopt
    );

    void warning(std::string_view code, FileId file, Span span, std::string message);

    void note(std::string_view code, FileId file, Span span, std::string message);

    [[nodiscard]] const std::vector<Diagnostic>& all() const {
        return items_;
    }

    void append(const Diagnostic& diagnostic);

    [[nodiscard]] bool has_errors() const {
        return error_count_ > 0;
    }

    [[nodiscard]] std::size_t error_count() const {
        return error_count_;
    }

  private:
    std::vector<Diagnostic> items_;
    std::size_t error_count_ = 0;
};

[[nodiscard]] std::string_view severity_name(Severity severity);

[[nodiscard]] std::string render(const Diagnostic& diagnostic, const SourceMap& sources);

}
