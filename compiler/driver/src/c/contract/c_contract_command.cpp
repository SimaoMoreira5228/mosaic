#include "c/contract/c_contract_command.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "c/analyze/c_analyze.hpp"
#include "c/contract/c_contracts.hpp"
#include "commands.hpp"
#include "contract.hpp"
#include "project/deps/resolve.hpp"
#include "project/package/manifest.hpp"
#include "run/source_io.hpp"
#include "summary.hpp"

namespace mosaic::driver {

namespace {

void print_contract_diagnostics(const c_contract::ContractSet& set) {
    for (const c_contract::Diagnostic& diagnostic : set.diagnostics) {
        std::cerr << c_contract::severity_name(diagnostic.severity) << '[' << diagnostic.code
                  << "]: " << diagnostic.file << ':' << diagnostic.line << ':' << diagnostic.column
                  << ": " << diagnostic.message << '\n';
    }
}

std::string quote_text(std::string_view text) {
    std::string out = "\"";
    for (const char character : text) {
        switch (character) {
        case '\\':
            out += "\\\\";
            break;
        case '"':
            out += "\\\"";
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
            out.push_back(character);
            break;
        }
    }
    out += '"';
    return out;
}

int check_contracts(const std::vector<std::string>& paths, std::ostream& output) {
    if (paths.empty()) {
        std::cerr << "error: c-contract check needs at least one .mosc file\n";
        return exit_usage;
    }
    const c_contract::ContractSet set = c_contract::load_contract_files(paths);
    print_contract_diagnostics(set);
    if (set.has_errors()) {
        return exit_failure;
    }
    for (const c_contract::LoadedContract& loaded : set.contracts) {
        const c_contract::Contract& contract = loaded.contract;
        const bool reviewed = contract.provenance == c_contract::Provenance::Reviewed;
        output << "contract " << contract.name << " ["
               << c_contract::provenance_name(contract.provenance)
               << "] contracted-safe=" << (reviewed ? "yes" : "no") << " hash=" << loaded.hash
               << " functions=" << contract.functions.size()
               << " source=" << quote_text(contract.source)
               << " version=" << quote_text(contract.version)
               << " target=" << quote_text(contract.target) << " path=" << loaded.path << '\n';
    }
    return exit_ok;
}

std::string trim(std::string_view text) {
    std::size_t first = 0;
    while (first < text.size() && std::isspace(static_cast<unsigned char>(text[first])) != 0) {
        ++first;
    }
    std::size_t last = text.size();
    while (last > first && std::isspace(static_cast<unsigned char>(text[last - 1])) != 0) {
        --last;
    }
    return std::string(text.substr(first, last - first));
}

std::string identifier_from(std::string_view text) {
    std::string out;
    for (const char character : text) {
        if (std::isalnum(static_cast<unsigned char>(character)) != 0 || character == '_') {
            out.push_back(character);
        } else {
            out.push_back('_');
        }
    }
    if (out.empty()) {
        out = "inferred";
    }
    if (std::isdigit(static_cast<unsigned char>(out.front())) != 0) {
        out.insert(0, "c_");
    }
    return out;
}

std::string normalize_type_name(std::string_view text) {
    std::string out;
    std::string token;
    auto flush = [&]() {
        if (token == "const" || token == "volatile" || token == "struct" || token == "enum" ||
            token == "union" || token == "restrict") {
            token.clear();
            return;
        }
        out += token;
        token.clear();
    };
    for (const char character : text) {
        if (std::isalnum(static_cast<unsigned char>(character)) != 0 || character == '_') {
            token.push_back(character);
            continue;
        }
        flush();
    }
    flush();
    return out;
}

bool integer_type_name(std::string_view type) {
    const std::string normalized = normalize_type_name(type);
    return normalized.find("int") != std::string::npos ||
        normalized.find("long") != std::string::npos ||
        normalized.find("short") != std::string::npos ||
        normalized.find("size") != std::string::npos ||
        normalized.find("bool") != std::string::npos ||
        normalized.find("char") != std::string::npos;
}

c_contract::ArgFact infer_argument(std::string_view type) {
    const std::string trimmed = trim(type);
    const std::size_t depth =
        static_cast<std::size_t>(std::count(trimmed.begin(), trimmed.end(), '*'));
    const std::string base = normalize_type_name(trimmed);
    if (trimmed.find("(*") != std::string::npos) {
        return c_contract::ArgFact{.role = c_contract::Role::RawPointer, .params = {}};
    }
    if (depth >= 2) {
        return c_contract::ArgFact{
            .role = c_contract::Role::OutNullableHandle,
            .params = {base.empty() ? "void" : base},
        };
    }
    if (depth == 1) {
        if (base.find("char") != std::string::npos) {
            return c_contract::ArgFact{.role = c_contract::Role::CString, .params = {}};
        }
        return c_contract::ArgFact{
            .role = c_contract::Role::BorrowedHandle,
            .params = {base.empty() ? "void" : base},
        };
    }
    return c_contract::ArgFact{.role = c_contract::Role::Scalar, .params = {}};
}

c_contract::ArgFact infer_result(std::string_view type) {
    const std::string trimmed = trim(type);
    if (trimmed == "void") {
        return c_contract::ArgFact{.role = c_contract::Role::Void, .params = {}};
    }
    const std::string base = normalize_type_name(trimmed);
    if (trimmed.find('*') != std::string::npos) {
        return c_contract::ArgFact{
            .role = c_contract::Role::RawPointer,
            .params = base.empty() ? std::vector<std::string>{} : std::vector<std::string>{base},
        };
    }
    if (integer_type_name(trimmed)) {
        return c_contract::ArgFact{.role = c_contract::Role::StatusCode, .params = {}};
    }
    return c_contract::ArgFact{.role = c_contract::Role::Scalar, .params = {}};
}

std::vector<c_contract::Constant> infer_constants(const std::string& path) {
    std::map<std::string, long long> values;
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return {};
    }
    std::string line;
    while (std::getline(stream, line)) {
        const std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed.front() != '#') {
            continue;
        }
        std::string_view rest(trimmed);
        rest.remove_prefix(1);
        while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.front())) != 0) {
            rest.remove_prefix(1);
        }
        if (!rest.starts_with("define")) {
            continue;
        }
        rest.remove_prefix(6);
        if (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.front())) == 0) {
            continue;
        }
        while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.front())) != 0) {
            rest.remove_prefix(1);
        }
        std::size_t name_size = 0;
        while (name_size < rest.size() &&
               (std::isalnum(static_cast<unsigned char>(rest[name_size])) != 0 ||
                rest[name_size] == '_')) {
            ++name_size;
        }
        if (name_size == 0) {
            continue;
        }
        const std::string name(rest.substr(0, name_size));
        if (!std::isalpha(static_cast<unsigned char>(name.front())) && name.front() != '_') {
            continue;
        }
        rest.remove_prefix(name_size);
        if (!rest.empty() && rest.front() == '(') {
            continue;
        }
        const std::string value_text = trim(rest);
        if (value_text.empty()) {
            continue;
        }
        const char* begin = value_text.data();
        const char* end = begin + value_text.size();
        if (begin != end && *begin == '-') {
            ++begin;
        }
        while (begin != end && std::isdigit(static_cast<unsigned char>(*begin)) != 0) {
            ++begin;
        }
        if (begin == value_text.data() ||
            (begin == value_text.data() + 1 && value_text[0] == '-')) {
            continue;
        }
        const std::string_view number_view(
            value_text.data(),
            static_cast<std::size_t>(begin - value_text.data())
        );
        long long value = 0;
        const auto [parsed_end, error] =
            std::from_chars(number_view.data(), number_view.data() + number_view.size(), value);
        if (error != std::errc{} || parsed_end != number_view.data() + number_view.size()) {
            continue;
        }
        bool suffix_ok = true;
        for (const char* cursor = begin; cursor != end; ++cursor) {
            if (std::isspace(static_cast<unsigned char>(*cursor)) != 0) {
                continue;
            }
            const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(*cursor)));
            if (upper != 'U' && upper != 'L') {
                suffix_ok = false;
                break;
            }
        }
        if (!suffix_ok) {
            continue;
        }
        values.try_emplace(name, value);
    }
    std::vector<c_contract::Constant> constants;
    constants.reserve(values.size());
    for (const auto& [name, value] : values) {
        constants.push_back(c_contract::Constant{.name = name, .value = value});
    }
    return constants;
}

struct InferOptions {
    c_analyze::Options analysis;
    std::string output;
    std::string input;
    bool standard_set = false;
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
    std::string prefix(long_name);
    prefix += '=';
    if (argument.starts_with(prefix)) {
        return std::string(argument.substr(prefix.size()));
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

bool parse_infer_options(const std::vector<std::string>& arguments, InferOptions& options) {
    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const std::string_view argument = arguments[index];
        if (auto output_value = option_value(argument, "--output", 'o', arguments, index)) {
            options.output = std::move(*output_value);
        } else if (
            auto include_value = option_value(argument, "--include-dir", 'I', arguments, index)
        ) {
            options.analysis.include_dirs.push_back(std::move(*include_value));
        } else if (auto define_value = option_value(argument, "--define", 'D', arguments, index)) {
            options.analysis.defines.push_back(std::move(*define_value));
        } else if (auto std_value = option_value(argument, "--std", '\0', arguments, index)) {
            options.analysis.standard = std::move(*std_value);
            options.standard_set = true;
        } else if (auto target_value = option_value(argument, "--target", '\0', arguments, index)) {
            options.analysis.target = std::move(*target_value);
        } else if (
            auto sysroot_value = option_value(argument, "--sysroot", '\0', arguments, index)
        ) {
            options.analysis.sysroot = std::move(*sysroot_value);
        } else if (argument.starts_with("-")) {
            std::cerr << "error: unknown c-contract infer argument `" << argument << "`\n";
            return false;
        } else if (options.input.empty()) {
            options.input = std::string(argument);
        } else {
            std::cerr << "error: c-contract infer takes exactly one header or library module\n";
            return false;
        }
    }
    if (options.input.empty()) {
        std::cerr << "error: c-contract infer needs a header path or module name\n";
        return false;
    }
    return true;
}

bool resolve_infer_input(
    InferOptions& options,
    std::string& header_path,
    std::string& source_label,
    std::string& name
) {
    std::error_code error;
    const std::filesystem::path input(options.input);
    if (std::filesystem::is_regular_file(input, error)) {
        const std::filesystem::path canonical = std::filesystem::weakly_canonical(input, error);
        header_path = (error ? input : canonical).string();
        source_label = options.input;
        name = input.stem().string();
        if (options.analysis.include_dirs.empty() && !input.parent_path().empty()) {
            options.analysis.include_dirs.push_back(input.parent_path().string());
        }
        return true;
    }

    const std::optional<std::filesystem::path> manifest_path =
        find_project_manifest(std::filesystem::current_path());
    if (!manifest_path) {
        std::cerr << "error: no C header found at `" << options.input
                  << "` and no mosaic.toml for a library module\n";
        return false;
    }
    std::string manifest_error;
    const std::optional<Manifest> manifest = load_manifest(*manifest_path, manifest_error);
    if (!manifest) {
        std::cerr << "error: " << manifest_error << '\n';
        return false;
    }
    const CLibrary* found = nullptr;
    for (const CLibrary& library : manifest->c_libraries) {
        if (library.name == options.input) {
            found = &library;
            break;
        }
    }
    if (found == nullptr) {
        std::cerr << "error: no `[c.*]` library named `" << options.input << "`\n";
        return false;
    }
    if (found->headers.empty()) {
        std::cerr << "error: `[c." << found->name << "]` has no headers to infer from\n";
        return false;
    }
    source_label = found->headers.front();
    std::filesystem::path candidate = manifest->root / source_label;
    if (!std::filesystem::is_regular_file(candidate, error)) {
        candidate = std::filesystem::path(source_label);
    }
    if (!std::filesystem::is_regular_file(candidate, error)) {
        std::cerr << "error: cannot find header `" << source_label << "` for `" << found->name
                  << "`\n";
        return false;
    }
    header_path = std::filesystem::weakly_canonical(candidate, error).string();
    name = found->name;
    for (const std::string& directory : found->include_dirs) {
        options.analysis.include_dirs.push_back((manifest->root / directory).string());
    }
    options.analysis.include_dirs.push_back(manifest->root.string());
    for (const std::string& define : found->defines) {
        options.analysis.defines.push_back(define);
    }
    if (!options.standard_set && !found->standard.empty()) {
        options.analysis.standard = found->standard;
    }
    return true;
}

int infer_contract(const std::vector<std::string>& arguments, std::ostream& output) {
    InferOptions options;
    if (!parse_infer_options(arguments, options)) {
        return exit_usage;
    }
    options.analysis.standard = options.standard_set ? options.analysis.standard : "c11";
    std::string header_path;
    std::string source_label;
    std::string name;
    if (!resolve_infer_input(options, header_path, source_label, name)) {
        return exit_failure;
    }
    const c_analyze::Summary summary = c_analyze::summarize(header_path, options.analysis);
    for (const std::string& diagnostic : summary.diagnostics) {
        std::cerr << diagnostic << '\n';
    }
    if (!summary.error.empty()) {
        std::cerr << "error: " << header_path << ": " << summary.error << '\n';
        return exit_failure;
    }

    c_contract::Contract contract;
    contract.name = identifier_from(name);
    contract.source = source_label;
    contract.version = "unknown";
    contract.target = options.analysis.target.empty() ? "host" : options.analysis.target;
    contract.provenance = c_contract::Provenance::Inferred;
    contract.evidence = "inferred from C declarations";
    contract.constants = infer_constants(header_path);
    for (const c_analyze::FunctionSummary& function : summary.functions) {
        c_contract::FunctionContract entry;
        entry.name = function.name;
        entry.result = infer_result(function.return_type);
        entry.args.reserve(function.parameter_types.size());
        for (const std::string& parameter : function.parameter_types) {
            entry.args.push_back(infer_argument(parameter));
        }
        contract.functions.push_back(std::move(entry));
    }
    std::ranges::sort(
        contract.functions,
        [](const c_contract::FunctionContract& left, const c_contract::FunctionContract& right) {
            return left.name < right.name;
        }
    );

    const std::string text = c_contract::emit_contract(contract);
    if (options.output.empty()) {
        output << text;
        return exit_ok;
    }
    if (!write_file(options.output, text)) {
        std::cerr << "error: cannot write " << options.output << '\n';
        return exit_failure;
    }
    return exit_ok;
}

}

int c_contract_command(const std::vector<std::string>& arguments, std::ostream& output) {
    if (arguments.empty()) {
        std::cerr << "error: c-contract needs `check` or `infer`\n";
        return exit_usage;
    }
    const std::string_view subcommand = arguments.front();
    std::vector<std::string> rest(arguments.begin() + 1, arguments.end());
    if (subcommand == "check") {
        return check_contracts(rest, output);
    }
    if (subcommand == "infer") {
        return infer_contract(rest, output);
    }
    std::cerr << "error: unknown c-contract subcommand `" << subcommand << "`\n";
    return exit_usage;
}

}
