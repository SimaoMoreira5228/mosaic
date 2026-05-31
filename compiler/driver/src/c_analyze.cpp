#include "c_analyze.hpp"

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "diagnostics_json.hpp"
#include "pipeline.hpp"
#include "summary.hpp"

namespace mosaic::driver {

namespace {

enum class OutputFormat : std::uint8_t {
    Human,
    Json,
};

std::optional<std::string> option_value(
    std::string_view argument,
    std::string_view long_name,
    char short_name,
    const std::vector<std::string>& arguments,
    std::size_t& index
) {
    if (argument == long_name && index + 1 < arguments.size()) {
        return arguments[++index];
    }
    std::string long_prefix = std::string(long_name);
    long_prefix += '=';
    if (argument.starts_with(long_prefix)) {
        return std::string(argument.substr(long_prefix.size()));
    }
    if (short_name == '\0' || argument.empty() || argument.front() != short_name) {
        return std::nullopt;
    }
    if (argument.size() == 1) {
        if (index + 1 < arguments.size()) {
            return arguments[++index];
        }
        return std::nullopt;
    }
    return std::string(argument.substr(1));
}

std::string standard_name(std::string value) {
    if (value.starts_with("-std=")) {
        value.erase(0, 5);
    }
    return value;
}

void append_string_array(
    std::string& out,
    std::string_view name,
    const std::vector<std::string>& values,
    std::string_view indent
) {
    out += indent;
    append_json_string(out, name);
    out += ": [";
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0) {
            out += ", ";
        }
        append_json_string(out, values[index]);
    }
    out += ']';
}

void append_function(std::string& out, const c_analyze::FunctionSummary& function) {
    out += "    {\n";
    out += "      \"name\": ";
    append_json_string(out, function.name);
    out += ",\n";
    out += "      \"return_type\": ";
    append_json_string(out, function.return_type);
    out += ",\n";
    append_string_array(out, "parameters", function.parameter_types, "      ");
    out += ",\n";
    out += "      \"has_body\": ";
    out += function.has_body ? "true" : "false";
    out += ",\n";
    out += "      \"storage_class\": ";
    append_json_string(out, c_analyze::storage_class_name(function.storage_class));
    out += ",\n";
    append_string_array(out, "callees", function.callees, "      ");
    out += ",\n";
    append_string_array(out, "allocators", function.allocators, "      ");
    out += ",\n";
    out += "      \"inline_assembly\": ";
    out += function.inline_assembly ? "true" : "false";
    out += ",\n";
    out += "      \"indirect_calls\": ";
    out += function.indirect_calls ? "true" : "false";
    out += ",\n";
    out += "      \"tier\": ";
    append_json_string(out, c_analyze::tier_name(function.tier));
    out += "\n";
    out += "    }";
}

void append_globals(std::string& out, const std::vector<c_analyze::GlobalSummary>& globals) {
    out += "  \"globals\": [";
    if (!globals.empty()) {
        out += '\n';
    }
    for (std::size_t index = 0; index < globals.size(); ++index) {
        const c_analyze::GlobalSummary& global = globals[index];
        out += "    {\n";
        out += "      \"name\": ";
        append_json_string(out, global.name);
        out += ",\n";
        out += "      \"type\": ";
        append_json_string(out, global.type);
        out += ",\n";
        out += "      \"is_static\": ";
        out += global.is_static ? "true" : "false";
        out += "\n";
        out += "    }";
        out += index + 1 == globals.size() ? "\n" : ",\n";
    }
    out += "  ]";
}

void append_records(std::string& out, const std::vector<c_analyze::RecordSummary>& records) {
    out += "  \"records\": [";
    if (!records.empty()) {
        out += '\n';
    }
    for (std::size_t index = 0; index < records.size(); ++index) {
        const c_analyze::RecordSummary& record = records[index];
        out += "    { \"name\": ";
        append_json_string(out, record.name);
        out += ", \"complete\": ";
        out += record.complete ? "true" : "false";
        out += " }";
        out += index + 1 == records.size() ? "\n" : ",\n";
    }
    out += "  ]";
}

void append_enums(std::string& out, const std::vector<c_analyze::EnumSummary>& enums) {
    out += "  \"enums\": [";
    if (!enums.empty()) {
        out += '\n';
    }
    for (std::size_t index = 0; index < enums.size(); ++index) {
        const c_analyze::EnumSummary& enumeration = enums[index];
        out += "    { \"name\": ";
        append_json_string(out, enumeration.name);
        out += ", \"complete\": ";
        out += enumeration.complete ? "true" : "false";
        out += " }";
        out += index + 1 == enums.size() ? "\n" : ",\n";
    }
    out += "  ]";
}

void append_macros(std::string& out, const std::vector<c_analyze::MacroSummary>& macros) {
    out += "  \"macros\": [";
    if (!macros.empty()) {
        out += '\n';
    }
    for (std::size_t index = 0; index < macros.size(); ++index) {
        const c_analyze::MacroSummary& macro = macros[index];
        out += "    { \"name\": ";
        append_json_string(out, macro.name);
        out += ", \"function_like\": ";
        out += macro.function_like ? "true" : "false";
        out += " }";
        out += index + 1 == macros.size() ? "\n" : ",\n";
    }
    out += "  ]";
}

void append_summary(std::string& out, const c_analyze::Summary& summary) {
    out += "{\n";
    out += "  \"path\": ";
    append_json_string(out, summary.path);
    out += ",\n";
    out += "  \"had_diagnostics\": ";
    out += summary.had_diagnostics ? "true" : "false";
    out += ",\n";
    out += "  \"functions\": [";
    if (!summary.functions.empty()) {
        out += '\n';
    }
    for (std::size_t index = 0; index < summary.functions.size(); ++index) {
        append_function(out, summary.functions[index]);
        out += index + 1 == summary.functions.size() ? "\n" : ",\n";
    }
    out += "  ],\n";
    append_globals(out, summary.globals);
    out += ",\n";
    append_records(out, summary.records);
    out += ",\n";
    append_enums(out, summary.enums);
    out += ",\n";
    append_macros(out, summary.macros);
    out += "\n}";
}

std::string indented(std::string_view text, std::string_view indent) {
    std::string out;
    bool line_start = true;
    for (const char character : text) {
        if (line_start) {
            out += indent;
        }
        out += character;
        line_start = character == '\n';
    }
    return out;
}

std::string join(const std::vector<std::string>& values, std::string_view separator) {
    std::string out;
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0) {
            out += separator;
        }
        out += values[index];
    }
    return out;
}

void print_function_human(const c_analyze::FunctionSummary& function) {
    std::cout << "fn " << function.name << '(';
    for (std::size_t index = 0; index < function.parameter_types.size(); ++index) {
        if (index != 0) {
            std::cout << ", ";
        }
        std::cout << function.parameter_types[index];
    }
    std::cout << ") -> " << function.return_type << " [tier " << c_analyze::tier_name(function.tier)
              << "]\n";

    if (!function.callees.empty()) {
        std::cout << "  calls: " << join(function.callees, ", ") << '\n';
    }
    if (!function.allocators.empty()) {
        std::cout << "  allocators: " << join(function.allocators, ", ") << '\n';
    }

    std::vector<std::string> unresolved;
    if (function.inline_assembly) {
        unresolved.emplace_back("inline asm");
    }
    if (function.indirect_calls) {
        unresolved.emplace_back("indirect call");
    }
    if (!unresolved.empty()) {
        std::cout << "  unresolved: " << join(unresolved, ", ") << '\n';
    }
}

void print_human(const std::vector<c_analyze::Summary>& summaries) {
    for (std::size_t file = 0; file < summaries.size(); ++file) {
        const c_analyze::Summary& summary = summaries[file];
        if (summaries.size() > 1) {
            if (file != 0) {
                std::cout << '\n';
            }
            std::cout << summary.path << ":\n";
        }
        for (std::size_t index = 0; index < summary.functions.size(); ++index) {
            print_function_human(summary.functions[index]);
            if (index + 1 != summary.functions.size()) {
                std::cout << '\n';
            }
        }
    }
}

}

int c_analyze_command(const std::vector<std::string>& arguments) {
    OutputFormat format = OutputFormat::Human;
    c_analyze::Options options;
    std::vector<std::string> paths;

    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const std::string_view argument = arguments[index];
        if (auto format_value = option_value(argument, "--format", '\0', arguments, index)) {
            if (*format_value == "human") {
                format = OutputFormat::Human;
            } else if (*format_value == "json") {
                format = OutputFormat::Json;
            } else {
                std::cerr << "error: unsupported --format '" << *format_value
                          << "'; supported formats: human, json\n";
                return exit_usage;
            }
        } else if (
            auto include_dir = option_value(argument, "--include-dir", 'I', arguments, index)
        ) {
            options.include_dirs.push_back(std::move(*include_dir));
        } else if (auto define_value = option_value(argument, "--define", 'D', arguments, index)) {
            options.defines.push_back(std::move(*define_value));
        } else if (auto standard_value = option_value(argument, "--std", '\0', arguments, index)) {
            options.standard = standard_name(std::move(*standard_value));
        } else if (auto target_value = option_value(argument, "--target", '\0', arguments, index)) {
            options.target = std::move(*target_value);
        } else if (argument.starts_with("-")) {
            std::cerr << "error: unknown c-analyze argument `" << argument << "`\n";
            return exit_usage;
        } else {
            paths.emplace_back(argument);
        }
    }

    if (paths.empty()) {
        std::cerr << "error: c-analyze needs at least one C source or header\n";
        return exit_usage;
    }

    bool failed = false;
    std::vector<c_analyze::Summary> summaries;
    summaries.reserve(paths.size());
    for (const std::string& path : paths) {
        c_analyze::Summary summary = c_analyze::summarize(path, options);
        for (const std::string& diagnostic : summary.diagnostics) {
            std::cerr << diagnostic << '\n';
        }
        if (!summary.error.empty()) {
            std::cerr << "error: " << path << ": " << summary.error << '\n';
            failed = true;
            continue;
        }
        summaries.push_back(std::move(summary));
    }

    if (format == OutputFormat::Json) {
        if (summaries.size() == 1) {
            std::string json;
            append_summary(json, summaries.front());
            std::cout << json << '\n';
        } else {
            std::cout << "[\n";
            for (std::size_t index = 0; index < summaries.size(); ++index) {
                std::string json;
                append_summary(json, summaries[index]);
                std::cout << indented(json, "  ");
                std::cout << (index + 1 == summaries.size() ? "\n" : ",\n");
            }
            std::cout << "]\n";
        }
    } else {
        print_human(summaries);
    }

    return failed ? exit_failure : exit_ok;
}

}
