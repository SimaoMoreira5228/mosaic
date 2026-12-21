#include "build/module_summary.hpp"
#include "build/module_interface.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <string_view>
#include <variant>

#include "ast/codec.hpp"
#include "ast/dump/dump.hpp"
#include "build/build_identity.hpp"
#include "build/compiler.hpp"
#include "lexer/lexer.hpp"
#include "project/package/digest.hpp"
#include "run/pipeline.hpp"

#ifndef MOSAIC_VERSION
#define MOSAIC_VERSION "unknown"
#endif

namespace mosaic::driver {

namespace {

constexpr std::string_view summary_magic = "MOSSUM3\n";

void add_field(std::string& out, std::string_view label, std::string_view value) {
    out += label;
    out += ' ';
    out += std::to_string(value.size());
    out += ':';
    out += value;
    out += '\n';
}

void add_number(std::string& out, std::string_view label, std::uint64_t value) {
    out += label;
    out += ' ';
    out += std::to_string(value);
    out += '\n';
}

void add_hash_field(std::string& out, std::string_view label, std::string_view value) {
    out += label;
    out += ' ';
    out += value;
    out += '\n';
}

std::string hash_text(std::string_view text) {
    return sha256_hex(std::as_bytes(std::span(text)));
}

std::string summary_payload(const ModuleSummary& summary) {
    std::string out;
    add_hash_field(out, "context", summary.context_hash);
    add_field(out, "module", summary.module_path);
    add_field(out, "source-path", summary.source_path);
    add_hash_field(out, "source-hash", summary.source_hash);
    add_hash_field(out, "token-hash", summary.token_hash);
    add_hash_field(out, "semantic-hash", summary.semantic_hash);
    add_hash_field(out, "interface-hash", summary.interface_hash);
    add_hash_field(out, "codegen-hash", summary.codegen_hash);
    add_hash_field(out, "line-hash", summary.line_hash);
    add_number(out, "imports", summary.imports.size());
    for (const std::string& import : summary.imports) {
        add_field(out, "import", import);
    }
    add_number(out, "meta-dependencies", summary.meta_dependencies.size());
    for (const std::string& dependency : summary.meta_dependencies) {
        add_field(out, "meta", dependency);
    }
    add_number(out, "meta-inputs", summary.meta_inputs.size());
    for (const MetaCacheInput& input : summary.meta_inputs) {
        add_field(
            out,
            "meta-input",
            std::format("{}\x1f{}\x1f{}\x1f{}", input.path, input.start, input.end, input.hash)
        );
    }
    add_hash_field(out, "meta-environment", summary.meta_environment_hash);
    add_number(out, "functions", summary.functions.size());
    for (const FunctionSummary& fn : summary.functions) {
        out += "function ";
        out += fn.generic ? "1 " : "0 ";
        out += fn.has_body ? "1 " : "0 ";
        out += std::to_string(fn.name.size());
        out += ":";
        out += fn.name;
        out += " ";
        out += fn.signature_hash;
        out += " ";
        out += fn.body_hash;
        out += "\n";
    }
    add_number(out, "ast", summary.ast_bytes.size());
    out += summary.ast_bytes;
    out += "\n";
    add_number(out, "expanded-ast", summary.expanded_ast_bytes.size());
    out += summary.expanded_ast_bytes;
    out += "\n";
    return out;
}

bool read_line(
    std::string_view text,
    std::size_t& cursor,
    std::string_view& label,
    std::string_view& value
) {
    const std::size_t line_end = text.find('\n', cursor);
    if (line_end == std::string_view::npos) {
        return false;
    }
    const std::string_view line = text.substr(cursor, line_end - cursor);
    cursor = line_end + 1;
    const std::size_t space = line.find(' ');
    if (space == std::string_view::npos) {
        return false;
    }
    label = line.substr(0, space);
    value = line.substr(space + 1);
    return true;
}

bool read_field(
    std::string_view text,
    std::size_t& cursor,
    std::string_view expected,
    std::string& out
) {
    std::string_view label;
    std::string_view rest;
    if (!read_line(text, cursor, label, rest) || label != expected) {
        return false;
    }
    const std::size_t colon = rest.find(':');
    if (colon == std::string_view::npos) {
        return false;
    }
    std::size_t length = 0;
    for (std::size_t i = 0; i < colon; ++i) {
        const char ch = rest[i];
        if (ch < '0' || ch > '9') {
            return false;
        }
        length = length * 10 + static_cast<std::size_t>(ch - '0');
    }
    if (length != rest.size() - colon - 1) {
        return false;
    }
    out.assign(rest.substr(colon + 1));
    return true;
}

bool read_hash(
    std::string_view text,
    std::size_t& cursor,
    std::string_view expected,
    std::string& out
) {
    std::string_view label;
    std::string_view rest;
    if (!read_line(text, cursor, label, rest) || label != expected) {
        return false;
    }
    out.assign(rest);
    return true;
}

bool read_number(
    std::string_view text,
    std::size_t& cursor,
    std::string_view expected,
    std::size_t& out
) {
    std::string_view label;
    std::string_view rest;
    if (!read_line(text, cursor, label, rest) || label != expected || rest.empty()) {
        return false;
    }
    std::size_t number = 0;
    for (const char ch : rest) {
        if (ch < '0' || ch > '9') {
            return false;
        }
        number = number * 10 + static_cast<std::size_t>(ch - '0');
    }
    out = number;
    return true;
}

std::string file_contents(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return {};
    }
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

}

ModuleContext make_module_context(
    const Compilation& compilation,
    std::string manifest_hash,
    std::string contracts_hash
) {
    ModuleContext context;
    context.compiler_version = MOSAIC_VERSION;
    context.build_identity = compiler_build_identity();
    context.toolchain_identity = embedded_toolchain_identity();
    context.target = compilation.target;
    context.sysroot = compilation.sysroot;
    context.profile = compilation.set.profile;
    context.edition = compilation.set.edition;
    context.c_standard = compilation.set.standard;
    context.manifest_hash = std::move(manifest_hash);
    context.contracts_hash = std::move(contracts_hash);
    context.defines = compilation.set.defines;
    context.include_dirs = compilation.set.include_dirs;

    std::string material;
    add_field(material, "compiler", context.compiler_version);
    add_hash_field(material, "build", context.build_identity);
    add_hash_field(material, "toolchain", context.toolchain_identity);
    add_field(material, "target", context.target);
    add_field(material, "sysroot", context.sysroot);
    add_field(material, "profile", context.profile);
    add_field(material, "edition", context.edition);
    add_field(material, "c-standard", context.c_standard);
    add_hash_field(material, "manifest", context.manifest_hash);
    add_hash_field(material, "contracts", context.contracts_hash);
    add_number(material, "defines", context.defines.size());
    for (const std::string& define : context.defines) {
        add_field(material, "define", define);
    }
    add_number(material, "includes", context.include_dirs.size());
    for (const std::string& directory : context.include_dirs) {
        add_field(material, "include", directory);
    }
    context.hash = hash_text(material);
    return context;
}

std::string module_summary_key(
    const ModuleContext& context,
    std::string_view source_path,
    std::string_view source_text
) {
    std::string material;
    add_field(material, "summary", context.hash);
    add_field(material, "source-path", source_path);
    add_field(material, "token-hash", hash_module_tokens(source_text));
    return hash_text(material);
}

ModuleSummary summarize_module(
    const ModuleContext& context,
    std::string_view source_path,
    std::string_view source_text,
    const front::Ast& ast,
    const base::Interner& interner,
    std::span<const std::string> meta_dependencies
) {
    ModuleSummary summary;
    fill_module_metadata(
        context,
        summary,
        source_path,
        source_text,
        ast,
        interner,
        meta_dependencies
    );
    summary.ast_bytes = front::encode_ast(ast, interner);
    return summary;
}

bool refresh_module_summary(
    const ModuleContext& context,
    ModuleSummary& summary,
    std::string_view source_path,
    std::string_view source_text,
    const front::Ast& ast,
    const base::Interner& interner,
    std::span<const std::string> meta_dependencies
) {
    const std::string previous_path = summary.module_path;
    const std::string previous_hash = summary.source_hash;
    const std::string previous_line = summary.line_hash;
    const std::string previous_interface = summary.interface_hash;
    const std::string previous_codegen = summary.codegen_hash;
    const std::vector<std::string> previous_imports = summary.imports;
    const std::vector<std::string> previous_meta = summary.meta_dependencies;
    fill_module_metadata(
        context,
        summary,
        source_path,
        source_text,
        ast,
        interner,
        meta_dependencies
    );
    return previous_path != summary.module_path || previous_hash != summary.source_hash ||
        previous_line != summary.line_hash || previous_interface != summary.interface_hash ||
        previous_codegen != summary.codegen_hash || previous_imports != summary.imports ||
        previous_meta != summary.meta_dependencies;
}

std::string serialize_module_summary(const ModuleSummary& summary) {
    const std::string payload = summary_payload(summary);
    std::string out(summary_magic);
    out += payload;
    out += "checksum ";
    out += hash_text(payload);
    out += "\n";
    return out;
}

std::optional<ModuleSummary> deserialize_module_summary(
    std::string_view bytes,
    const ModuleContext& context,
    std::string_view source_path,
    std::string_view source_text,
    bool& corrupt
) {
    corrupt = false;
    if (!bytes.starts_with(summary_magic)) {
        corrupt = true;
        return std::nullopt;
    }
    const std::string_view body = bytes.substr(summary_magic.size());
    const std::size_t checksum_pos = body.rfind("checksum ");
    if (checksum_pos == std::string_view::npos) {
        corrupt = true;
        return std::nullopt;
    }
    const std::string_view payload = body.substr(0, checksum_pos);
    std::string_view line = body.substr(checksum_pos);
    const std::size_t newline = line.find('\n');
    if (newline == std::string_view::npos || newline + 1 != line.size()) {
        corrupt = true;
        return std::nullopt;
    }
    const std::string expected = hash_text(payload);
    if (line.substr(9, newline - 9) != expected) {
        corrupt = true;
        return std::nullopt;
    }

    std::size_t cursor = 0;
    ModuleSummary summary;
    if (!read_hash(payload, cursor, "context", summary.context_hash)) {
        corrupt = true;
        return std::nullopt;
    }
    if (summary.context_hash != context.hash) {
        corrupt = true;
        return std::nullopt;
    }
    if (!read_field(payload, cursor, "module", summary.module_path) ||
        !read_field(payload, cursor, "source-path", summary.source_path) ||
        !read_hash(payload, cursor, "source-hash", summary.source_hash) ||
        !read_hash(payload, cursor, "token-hash", summary.token_hash) ||
        !read_hash(payload, cursor, "semantic-hash", summary.semantic_hash) ||
        !read_hash(payload, cursor, "interface-hash", summary.interface_hash) ||
        !read_hash(payload, cursor, "codegen-hash", summary.codegen_hash) ||
        !read_hash(payload, cursor, "line-hash", summary.line_hash)) {
        corrupt = true;
        return std::nullopt;
    }
    if (summary.source_path != source_path ||
        summary.token_hash != hash_module_tokens(source_text)) {
        corrupt = true;
        return std::nullopt;
    }
    summary.source_hash = hash_source_text(source_text);

    std::size_t count = 0;
    if (!read_number(payload, cursor, "imports", count)) {
        corrupt = true;
        return std::nullopt;
    }
    for (std::size_t i = 0; i < count; ++i) {
        std::string import;
        if (!read_field(payload, cursor, "import", import)) {
            corrupt = true;
            return std::nullopt;
        }
        summary.imports.push_back(std::move(import));
    }

    if (!read_number(payload, cursor, "meta-dependencies", count)) {
        corrupt = true;
        return std::nullopt;
    }
    for (std::size_t i = 0; i < count; ++i) {
        std::string dependency;
        if (!read_field(payload, cursor, "meta", dependency)) {
            corrupt = true;
            return std::nullopt;
        }
        summary.meta_dependencies.push_back(std::move(dependency));
    }

    if (!read_number(payload, cursor, "meta-inputs", count)) {
        corrupt = true;
        return std::nullopt;
    }
    for (std::size_t i = 0; i < count; ++i) {
        std::string encoded;
        if (!read_field(payload, cursor, "meta-input", encoded)) {
            corrupt = true;
            return std::nullopt;
        }
        const std::size_t first = encoded.find('\x1f');
        const std::size_t second =
            first == std::string::npos ? first : encoded.find('\x1f', first + 1);
        const std::size_t third =
            second == std::string::npos ? second : encoded.find('\x1f', second + 1);
        if (third == std::string::npos) {
            corrupt = true;
            return std::nullopt;
        }
        MetaCacheInput input;
        input.path = encoded.substr(0, first);
        try {
            input.start = static_cast<std::uint32_t>(
                std::stoul(encoded.substr(first + 1, second - first - 1))
            );
            input.end = static_cast<std::uint32_t>(
                std::stoul(encoded.substr(second + 1, third - second - 1))
            );
        } catch (...) {
            corrupt = true;
            return std::nullopt;
        }
        input.hash = encoded.substr(third + 1);
        summary.meta_inputs.push_back(std::move(input));
    }
    if (!read_hash(payload, cursor, "meta-environment", summary.meta_environment_hash)) {
        corrupt = true;
        return std::nullopt;
    }

    if (!read_number(payload, cursor, "functions", count)) {
        corrupt = true;
        return std::nullopt;
    }
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t line_end = payload.find('\n', cursor);
        if (line_end == std::string_view::npos) {
            corrupt = true;
            return std::nullopt;
        }
        const std::string_view row = payload.substr(cursor, line_end - cursor);
        cursor = line_end + 1;
        const std::size_t s1 = row.find(' ');
        const std::size_t s2 = s1 == std::string_view::npos ? s1 : row.find(' ', s1 + 1);
        const std::size_t s3 = s2 == std::string_view::npos ? s2 : row.find(' ', s2 + 1);
        const std::size_t s4 = s3 == std::string_view::npos ? s3 : row.find(' ', s3 + 1);
        if (s4 == std::string_view::npos || row.substr(0, s1) != "function") {
            corrupt = true;
            return std::nullopt;
        }
        FunctionSummary fn;
        fn.generic = row.substr(s1 + 1, s2 - s1 - 1) == "1";
        fn.has_body = row.substr(s2 + 1, s3 - s2 - 1) == "1";
        const std::string_view name_spec = row.substr(s3 + 1, s4 - s3 - 1);
        const std::size_t colon = name_spec.find(':');
        if (colon == std::string_view::npos) {
            corrupt = true;
            return std::nullopt;
        }
        std::size_t name_length = 0;
        for (std::size_t j = 0; j < colon; ++j) {
            if (name_spec[j] < '0' || name_spec[j] > '9') {
                corrupt = true;
                return std::nullopt;
            }
            name_length = name_length * 10 + static_cast<std::size_t>(name_spec[j] - '0');
        }
        if (name_length != name_spec.size() - colon - 1) {
            corrupt = true;
            return std::nullopt;
        }
        fn.name.assign(name_spec.substr(colon + 1));
        const std::size_t s5 = row.find(' ', s4 + 1);
        if (s5 == std::string_view::npos) {
            corrupt = true;
            return std::nullopt;
        }
        fn.signature_hash.assign(row.substr(s4 + 1, s5 - s4 - 1));
        fn.body_hash.assign(row.substr(s5 + 1));
        summary.functions.push_back(std::move(fn));
    }

    auto read_blob = [&](std::string_view label, std::string& out) {
        std::size_t size = 0;
        if (!read_number(payload, cursor, label, size) || size > payload.size() - cursor ||
            cursor + size >= payload.size() || payload[cursor + size] != '\n') {
            return false;
        }
        out.assign(payload.substr(cursor, size));
        cursor += size + 1;
        return true;
    };
    if (!read_blob("ast", summary.ast_bytes) ||
        !read_blob("expanded-ast", summary.expanded_ast_bytes)) {
        corrupt = true;
        return std::nullopt;
    }
    if (cursor != payload.size()) {
        corrupt = true;
        return std::nullopt;
    }
    summary.from_cache = true;
    return summary;
}

const ModuleSummary*
find_module_summary(const Compilation& compilation, std::string_view module_path) {
    for (const ModuleSummary& summary : compilation.module_summaries) {
        if (summary.module_path == module_path) {
            return &summary;
        }
    }
    return nullptr;
}

std::string module_interface_hash(const Compilation& compilation, std::string_view module_path) {
    if (const ModuleSummary* summary = find_module_summary(compilation, module_path)) {
        return summary->interface_hash;
    }
    return {};
}

std::vector<std::string>
direct_import_interface_hashes(const Compilation& compilation, const ModuleSummary& summary) {
    std::vector<std::pair<std::string, std::string>> pairs;
    for (const std::string& import : summary.imports) {
        if (const ModuleSummary* found = find_module_summary(compilation, import)) {
            pairs.emplace_back(import, found->interface_hash);
        }
    }
    std::ranges::sort(pairs);
    std::vector<std::string> hashes;
    for (const auto& [path, hash] : pairs) {
        hashes.push_back(path);
        hashes.push_back(hash);
    }
    return hashes;
}

std::vector<std::string>
direct_import_codegen_hashes(const Compilation& compilation, const ModuleSummary& summary) {
    std::vector<std::pair<std::string, std::string>> pairs;
    for (const std::string& import : summary.imports) {
        if (const ModuleSummary* found = find_module_summary(compilation, import)) {
            pairs.emplace_back(import, found->codegen_hash);
        }
    }
    std::ranges::sort(pairs);
    std::vector<std::string> hashes;
    for (const auto& [path, hash] : pairs) {
        hashes.push_back(path);
        hashes.push_back(hash);
    }
    return hashes;
}

std::string contract_fingerprint(const std::string& root) {
    if (root.empty()) {
        return hash_text("contracts:none");
    }
    std::error_code error;
    std::vector<std::filesystem::path> files;
    for (auto iterator = std::filesystem::recursive_directory_iterator(
             root,
             std::filesystem::directory_options::skip_permission_denied,
             error
         );
         iterator != std::filesystem::recursive_directory_iterator();
         ++iterator) {
        if (iterator->is_directory(error)) {
            const std::string name = iterator->path().filename().string();
            if (name == ".git" || name == "build" || name == "target" || name == "cache") {
                iterator.disable_recursion_pending();
            }
            continue;
        }
        if (iterator->is_regular_file(error) && iterator->path().extension() == ".mosc") {
            files.push_back(iterator->path());
        }
    }
    std::ranges::sort(files);
    std::string material;
    for (const std::filesystem::path& file : files) {
        add_field(material, "path", file.lexically_relative(root).generic_string());
        add_field(material, "contents", file_contents(file));
    }
    if (files.empty()) {
        return hash_text("contracts:none");
    }
    return hash_text(material);
}

}
