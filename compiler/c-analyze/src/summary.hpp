#pragma once

#include <string>
#include <string_view>
#include <vector>

#include <cstdint>

namespace mosaic::c_contract {
struct ContractSet;
}

namespace mosaic::c_analyze {

enum class StorageClass : std::uint8_t {
    None,
    Static,
    Extern,
};

enum class Tier : std::uint8_t {
    A,
    Summary,
};

struct FunctionSummary {
    std::string name;
    std::string return_type;
    std::vector<std::string> parameter_types;
    bool has_body = false;
    StorageClass storage_class = StorageClass::None;
    std::vector<std::string> callees;
    std::vector<std::string> allocators;
    bool inline_assembly = false;
    bool indirect_calls = false;
    Tier tier = Tier::Summary;
};

struct GlobalSummary {
    std::string name;
    std::string type;
    bool is_static = false;
};

struct RecordSummary {
    std::string name;
    bool complete = false;
};

struct EnumSummary {
    std::string name;
    bool complete = false;
};

struct MacroSummary {
    std::string name;
    bool function_like = false;
};

struct Options {
    std::vector<std::string> include_dirs;
    std::vector<std::string> defines;
    std::vector<std::string> undefines;
    std::string standard = "c11";
    std::string target;
    std::string sysroot;
    const c_contract::ContractSet* contracts = nullptr;
};

enum class DiagnosticSeverity : std::uint8_t {
    Note,
    Remark,
    Warning,
    Error,
    Fatal,
};

struct Diagnostic {
    std::string file;
    std::string message;
    std::string id;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
    DiagnosticSeverity severity = DiagnosticSeverity::Note;
};

enum class FindingSeverity : std::uint8_t {
    Warning,
    Error,
};

enum class EvidenceClass : std::uint8_t {
    Proved,
    Potential,
    Unknown,
    Reviewed,
    Inferred,
};

struct SupportingLocation {
    std::string file;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
    std::string role;
    std::string detail;
};

struct Finding {
    std::string function;
    std::string file;
    std::string code;
    std::string message;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
    FindingSeverity severity = FindingSeverity::Warning;
    EvidenceClass evidence = EvidenceClass::Unknown;
    std::string contract;
    std::string contract_hash;
    std::vector<SupportingLocation> supporting_locations;
};

struct Summary {
    std::string path;
    bool had_diagnostics = false;
    std::string error;
    std::vector<std::string> diagnostics;
    std::vector<Diagnostic> structured;
    std::vector<Finding> findings;
    bool contract_error = false;
    std::vector<FunctionSummary> functions;
    std::vector<GlobalSummary> globals;
    std::vector<RecordSummary> records;
    std::vector<EnumSummary> enums;
    std::vector<MacroSummary> macros;
};

[[nodiscard]] Summary summarize(std::string_view source_path, const Options& options);

[[nodiscard]] Summary
summarize_source(std::string_view source_path, std::string_view code, const Options& options);

[[nodiscard]] const char* tier_name(Tier tier);
[[nodiscard]] const char* storage_class_name(StorageClass storage_class);
[[nodiscard]] const char* diagnostic_severity_name(DiagnosticSeverity severity);
[[nodiscard]] const char* finding_severity_name(FindingSeverity severity);
[[nodiscard]] const char* evidence_class_name(EvidenceClass evidence);

}
