#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ast/ast.hpp"
#include "interner.hpp"

namespace mosaic::driver {

struct Compilation;

struct ModuleContext {
    std::string compiler_version;
    std::string build_identity;
    std::string toolchain_identity;
    std::string target;
    std::string sysroot;
    std::string profile;
    std::string edition;
    std::string c_standard;
    std::string manifest_hash;
    std::string contracts_hash;
    std::vector<std::string> defines;
    std::vector<std::string> include_dirs;
    std::string hash;
};

struct FunctionSummary {
    std::string name;
    std::string signature_hash;
    std::string body_hash;
    bool generic = false;
    bool has_body = false;
};

struct MetaCacheInput {
    std::string path;
    std::uint32_t start = 0;
    std::uint32_t end = 0;
    std::string hash;

    bool operator==(const MetaCacheInput&) const = default;
};

struct ModuleSummary {
    std::string context_hash;
    std::string module_path;
    std::string source_path;
    std::string source_hash;
    std::string token_hash;
    std::string semantic_hash;
    std::string interface_hash;
    std::string codegen_hash;
    std::string line_hash;
    std::vector<std::string> imports;
    std::vector<std::string> meta_dependencies;
    std::vector<MetaCacheInput> meta_inputs;
    std::string meta_environment_hash;
    std::vector<FunctionSummary> functions;
    std::string ast_bytes;
    std::string expanded_ast_bytes;
    bool from_cache = false;
};

struct ModuleSummaryStats {
    std::size_t loaded = 0;
    std::size_t parsed = 0;
    std::size_t saved = 0;
    std::size_t corrupt = 0;
    std::size_t meta_reused = 0;
};

ModuleContext make_module_context(
    const Compilation& compilation,
    std::string manifest_hash = {},
    std::string contracts_hash = {}
);

std::string module_summary_key(
    const ModuleContext& context,
    std::string_view source_path,
    std::string_view source_text
);

std::string hash_source_text(std::string_view text);

ModuleSummary summarize_module(
    const ModuleContext& context,
    std::string_view source_path,
    std::string_view source_text,
    const front::Ast& ast,
    const base::Interner& interner,
    std::span<const std::string> meta_dependencies = {}
);

bool refresh_module_summary(
    const ModuleContext& context,
    ModuleSummary& summary,
    std::string_view source_path,
    std::string_view source_text,
    const front::Ast& ast,
    const base::Interner& interner,
    std::span<const std::string> meta_dependencies = {}
);

std::string serialize_module_summary(const ModuleSummary& summary);

std::optional<ModuleSummary> deserialize_module_summary(
    std::string_view bytes,
    const ModuleContext& context,
    std::string_view source_path,
    std::string_view source_text,
    bool& corrupt
);

const ModuleSummary*
find_module_summary(const Compilation& compilation, std::string_view module_path);

std::string module_interface_hash(const Compilation& compilation, std::string_view module_path);

std::vector<std::string>
direct_import_interface_hashes(const Compilation& compilation, const ModuleSummary& summary);

std::vector<std::string>
direct_import_codegen_hashes(const Compilation& compilation, const ModuleSummary& summary);

std::string contract_fingerprint(const std::string& root);

}
