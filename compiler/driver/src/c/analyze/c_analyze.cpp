#include "c/analyze/c_analyze.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <iostream>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "c/analyze/c_analyze_compdb.hpp"
#include "c/analyze/c_analyze_sarif.hpp"
#include "contract.hpp"
#include "diagnostics/diagnostics_json.hpp"
#include "project/deps/resolve.hpp"
#include "run/pipeline.hpp"
#include "summary.hpp"

namespace mosaic::driver {

namespace {

enum class OutputFormat : std::uint8_t {
    Human,
    Json,
    Sarif,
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
    if (short_name == '\0' || argument.size() < 2 || argument[0] != '-' ||
        argument[1] != short_name) {
        return std::nullopt;
    }
    if (argument.size() == 2) {
        if (index + 1 < arguments.size()) {
            return arguments[++index];
        }
        return std::nullopt;
    }
    return std::string(argument.substr(2));
}

void append_supporting_locations(
    std::string& out,
    const std::vector<c_analyze::SupportingLocation>& locations
) {
    out += "      \"supporting_locations\": [";
    if (!locations.empty()) {
        out += '\n';
    }
    for (std::size_t index = 0; index < locations.size(); ++index) {
        const c_analyze::SupportingLocation& location = locations[index];
        out += "        {\n";
        out += "          \"file\": ";
        append_json_string(out, location.file);
        out += ",\n";
        out += "          \"line\": ";
        out += std::to_string(location.line);
        out += ",\n";
        out += "          \"column\": ";
        out += std::to_string(location.column);
        out += ",\n";
        out += "          \"role\": ";
        append_json_string(out, location.role);
        out += ",\n";
        out += "          \"detail\": ";
        append_json_string(out, location.detail);
        out += "\n        }";
        out += index + 1 == locations.size() ? "\n" : ",\n";
    }
    out += "      ]";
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

void append_diagnostics(std::string& out, const std::vector<c_analyze::Diagnostic>& diagnostics) {
    out += "  \"diagnostics\": [";
    if (!diagnostics.empty()) {
        out += '\n';
    }
    for (std::size_t index = 0; index < diagnostics.size(); ++index) {
        const c_analyze::Diagnostic& diagnostic = diagnostics[index];
        out += "    {\n";
        out += "      \"file\": ";
        append_json_string(out, diagnostic.file);
        out += ",\n";
        out += "      \"line\": ";
        out += std::to_string(diagnostic.line);
        out += ",\n";
        out += "      \"column\": ";
        out += std::to_string(diagnostic.column);
        out += ",\n";
        out += "      \"severity\": ";
        append_json_string(out, c_analyze::diagnostic_severity_name(diagnostic.severity));
        out += ",\n";
        out += "      \"message\": ";
        append_json_string(out, diagnostic.message);
        out += ",\n";
        out += "      \"id\": ";
        append_json_string(out, diagnostic.id);
        out += "\n";
        out += "    }";
        out += index + 1 == diagnostics.size() ? "\n" : ",\n";
    }
    out += "  ]";
}

void append_findings(std::string& out, const std::vector<c_analyze::Finding>& findings) {
    out += "  \"findings\": [";
    if (!findings.empty()) {
        out += '\n';
    }
    for (std::size_t index = 0; index < findings.size(); ++index) {
        const c_analyze::Finding& finding = findings[index];
        out += "    {\n";
        out += "      \"file\": ";
        append_json_string(out, finding.file);
        out += ",\n";
        out += "      \"line\": ";
        out += std::to_string(finding.line);
        out += ",\n";
        out += "      \"column\": ";
        out += std::to_string(finding.column);
        out += ",\n";
        out += "      \"function\": ";
        append_json_string(out, finding.function);
        out += ",\n";
        out += "      \"code\": ";
        append_json_string(out, finding.code);
        out += ",\n";
        out += "      \"severity\": ";
        append_json_string(out, c_analyze::finding_severity_name(finding.severity));
        out += ",\n";
        out += "      \"message\": ";
        append_json_string(out, finding.message);
        out += ",\n";
        out += "      \"evidence\": ";
        append_json_string(out, c_analyze::evidence_class_name(finding.evidence));
        out += ",\n";
        out += "      \"contract\": ";
        append_json_string(out, finding.contract);
        out += ",\n";
        out += "      \"contract_hash\": ";
        append_json_string(out, finding.contract_hash);
        out += ",\n";
        append_supporting_locations(out, finding.supporting_locations);
        out += "\n";
        out += "    }";
        out += index + 1 == findings.size() ? "\n" : ",\n";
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
    append_diagnostics(out, summary.structured);
    out += ",\n";
    append_findings(out, summary.findings);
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

void print_function_human(std::ostream& output, const c_analyze::FunctionSummary& function) {
    output << "fn " << function.name << '(';
    for (std::size_t index = 0; index < function.parameter_types.size(); ++index) {
        if (index != 0) {
            output << ", ";
        }
        output << function.parameter_types[index];
    }
    output << ") -> " << function.return_type << " [tier " << c_analyze::tier_name(function.tier)
           << "]\n";

    if (!function.callees.empty()) {
        output << "  calls: " << join(function.callees, ", ") << '\n';
    }
    if (!function.allocators.empty()) {
        output << "  allocators: " << join(function.allocators, ", ") << '\n';
    }

    std::vector<std::string> unresolved;
    if (function.inline_assembly) {
        unresolved.emplace_back("inline asm");
    }
    if (function.indirect_calls) {
        unresolved.emplace_back("indirect call");
    }
    if (!unresolved.empty()) {
        output << "  unresolved: " << join(unresolved, ", ") << '\n';
    }
}

void print_finding_human(std::ostream& output, const c_analyze::Finding& finding) {
    output << "  " << finding.code << ' ' << c_analyze::finding_severity_name(finding.severity)
           << ' ' << finding.file << ':' << finding.line << ':' << finding.column << ": "
           << finding.message << " [" << c_analyze::evidence_class_name(finding.evidence) << "]\n";
    if (!finding.contract.empty()) {
        output << "    contract " << finding.contract << " hash=" << finding.contract_hash << '\n';
    }
    for (const c_analyze::SupportingLocation& location : finding.supporting_locations) {
        output << "    support " << location.role << ' ' << location.file << ':' << location.line
               << ':' << location.column;
        if (!location.detail.empty()) {
            output << ' ' << location.detail;
        }
        output << '\n';
    }
}

void print_human(std::ostream& output, const std::vector<const c_analyze::Summary*>& summaries) {
    for (std::size_t file = 0; file < summaries.size(); ++file) {
        const c_analyze::Summary& summary = *summaries[file];
        if (summaries.size() > 1) {
            if (file != 0) {
                output << '\n';
            }
            output << summary.path << ":\n";
        }
        for (std::size_t index = 0; index < summary.functions.size(); ++index) {
            const c_analyze::FunctionSummary& function = summary.functions[index];
            print_function_human(output, function);
            for (const c_analyze::Finding& finding : summary.findings) {
                if (finding.function == function.name) {
                    print_finding_human(output, finding);
                }
            }
            if (index + 1 != summary.functions.size()) {
                output << '\n';
            }
        }
    }
}

void collect_mosc_tree(const std::filesystem::path& root, std::vector<std::string>& out) {
    std::error_code error;
    if (!std::filesystem::is_directory(root, error)) {
        return;
    }
    for (auto iterator = std::filesystem::recursive_directory_iterator(
             root,
             std::filesystem::directory_options::skip_permission_denied,
             error
         );
         iterator != std::filesystem::recursive_directory_iterator();
         ++iterator) {
        if (iterator->is_directory(error)) {
            const std::string name = iterator->path().filename().string();
            if (name == ".git" || name == "build" || name == "target") {
                iterator.disable_recursion_pending();
            }
            continue;
        }
        if (iterator->is_regular_file(error) && iterator->path().extension() == ".mosc") {
            out.push_back(iterator->path().string());
        }
    }
}

std::vector<std::string> discover_contracts_for(const std::string& source_path) {
    std::vector<std::string> paths;
    std::set<std::string> seen;
    auto add = [&](const std::string& path) {
        if (path.empty()) {
            return;
        }
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error)) {
            return;
        }
        const std::filesystem::path canonical = std::filesystem::weakly_canonical(path, error);
        const std::string key = (error ? std::filesystem::path(path) : canonical).string();
        if (seen.insert(key).second) {
            paths.push_back(key);
        }
    };
    const std::filesystem::path source(source_path);
    std::filesystem::path stem = source;
    stem.replace_extension(".mosc");
    add(stem.string());
    add(source_path + ".mosc");
    if (const auto manifest = find_project_manifest(source)) {
        std::vector<std::string> tree;
        collect_mosc_tree(manifest->parent_path(), tree);
        for (const std::string& path : tree) {
            add(path);
        }
    }
    std::ranges::sort(paths);
    return paths;
}

void print_contract_diagnostics(const c_contract::ContractSet& set) {
    for (const c_contract::Diagnostic& diagnostic : set.diagnostics) {
        std::cerr << c_contract::severity_name(diagnostic.severity) << '[' << diagnostic.code
                  << "]: " << diagnostic.file << ':' << diagnostic.line << ':' << diagnostic.column
                  << ": " << diagnostic.message << '\n';
    }
}

}

int c_analyze_command(const std::vector<std::string>& arguments, std::ostream& output) {
    OutputFormat format = OutputFormat::Human;
    c_analyze::Options options;
    std::vector<std::string> paths;
    std::vector<std::string> contract_paths;
    std::optional<std::string> compdb_path;

    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const std::string_view argument = arguments[index];
        if (auto format_value = option_value(argument, "--format", '\0', arguments, index)) {
            if (*format_value == "human") {
                format = OutputFormat::Human;
            } else if (*format_value == "json") {
                format = OutputFormat::Json;
            } else if (*format_value == "sarif") {
                format = OutputFormat::Sarif;
            } else {
                std::cerr << "error: unsupported --format '" << *format_value
                          << "'; supported formats: human, json, sarif\n";
                return exit_usage;
            }
        } else if (
            auto contract_value = option_value(argument, "--contract", '\0', arguments, index)
        ) {
            contract_paths.push_back(std::move(*contract_value));
        } else if (auto compdb_value = option_value(argument, "--compdb", '\0', arguments, index)) {
            if (compdb_path) {
                std::cerr << "error: --compdb may only be given once\n";
                return exit_usage;
            }
            compdb_path = std::move(*compdb_value);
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

    if (compdb_path && !paths.empty()) {
        std::cerr << "error: cannot combine --compdb with direct source files\n";
        return exit_usage;
    }
    if (!compdb_path) {
        std::size_t databases = 0;
        for (const std::string& path : paths) {
            if (std::filesystem::path(path).filename() == "compile_commands.json") {
                ++databases;
            }
        }
        if (databases != 0 && databases == 1 && paths.size() == 1) {
            compdb_path = std::move(paths.front());
            paths.clear();
        } else if (databases != 0) {
            std::cerr << "error: cannot mix a compilation database with direct source files\n";
            return exit_usage;
        }
    }
    if (compdb_path && compdb_path->empty()) {
        std::cerr << "error: --compdb needs a path\n";
        return exit_usage;
    }
    if (!compdb_path && paths.empty()) {
        std::cerr << "error: c-analyze needs at least one C source, header or compilation "
                     "database\n";
        return exit_usage;
    }

    std::vector<AnalysisInput> inputs;
    if (compdb_path) {
        std::expected<std::vector<AnalysisInput>, std::string> loaded =
            load_compilation_database(*compdb_path);
        if (!loaded) {
            std::cerr << "error: " << loaded.error() << '\n';
            return exit_failure;
        }
        if (loaded->empty()) {
            std::cerr << "error: compilation database '" << *compdb_path << "' has no entries\n";
            return exit_failure;
        }
        inputs = std::move(*loaded);
    } else {
        inputs.reserve(paths.size());
        for (std::string& path : paths) {
            inputs.push_back(AnalysisInput{.path = std::move(path), .options = options});
        }
    }

    bool failed = false;
    c_contract::ContractSet shared_contracts;
    if (!contract_paths.empty()) {
        shared_contracts = c_contract::load_contract_files(contract_paths);
        print_contract_diagnostics(shared_contracts);
        if (shared_contracts.has_errors()) {
            failed = true;
        }
    }
    std::vector<c_contract::ContractSet> discovered_sets(inputs.size());
    for (std::size_t index = 0; index < inputs.size(); ++index) {
        if (!contract_paths.empty()) {
            inputs[index].options.contracts =
                shared_contracts.has_errors() ? nullptr : &shared_contracts;
            continue;
        }
        const std::vector<std::string> found = discover_contracts_for(inputs[index].path);
        if (found.empty()) {
            continue;
        }
        discovered_sets[index] = c_contract::load_contract_files(found);
        print_contract_diagnostics(discovered_sets[index]);
        if (discovered_sets[index].has_errors()) {
            failed = true;
            continue;
        }
        inputs[index].options.contracts = &discovered_sets[index];
    }
    std::vector<c_analyze::Summary> summaries;
    summaries.reserve(inputs.size());
    for (const AnalysisInput& input : inputs) {
        c_analyze::Summary summary = c_analyze::summarize(input.path, input.options);
        for (const std::string& diagnostic : summary.diagnostics) {
            std::cerr << diagnostic << '\n';
        }
        if (!summary.error.empty()) {
            std::cerr << "error: " << input.path << ": " << summary.error << '\n';
            failed = true;
        }
        if (summary.contract_error) {
            failed = true;
        }
        summaries.push_back(std::move(summary));
    }

    if (format == OutputFormat::Sarif) {
        output << c_analyze_sarif(summaries);
    } else {
        std::vector<const c_analyze::Summary*> successful;
        successful.reserve(summaries.size());
        for (const c_analyze::Summary& summary : summaries) {
            if (summary.error.empty()) {
                successful.push_back(&summary);
            }
        }
        if (format == OutputFormat::Json) {
            if (successful.size() == 1) {
                std::string json;
                append_summary(json, *successful.front());
                output << json << '\n';
            } else {
                output << "[\n";
                for (std::size_t index = 0; index < successful.size(); ++index) {
                    std::string json;
                    append_summary(json, *successful[index]);
                    output << indented(json, "  ");
                    output << (index + 1 == successful.size() ? "\n" : ",\n");
                }
                output << "]\n";
            }
        } else {
            print_human(output, successful);
        }
    }

    return failed ? exit_failure : exit_ok;
}

}
