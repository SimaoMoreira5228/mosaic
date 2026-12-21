#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "importer.hpp"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/Lex/Preprocessor.h"

namespace mosaic::c_import {

enum class ConstantType : std::uint8_t {
    Int,
    UInt,
    Long,
    ULong,
    LongLong,
    ULongLong,
};

class Translation {
  public:
    Translation(
        clang::ASTContext& context,
        const clang::Preprocessor& preprocessor,
        std::string& out,
        std::string& accessor_decls,
        std::string& accessor_defs,
        std::vector<InterpWrapper>& interp_wrappers,
        std::string_view module,
        std::string_view header,
        std::string_view strip_prefix
    );

    void run();

    [[nodiscard]] const std::vector<std::string>& limitations() const {
        return limitations_;
    }

  private:
    struct BitfieldField {
        const clang::FieldDecl* field = nullptr;
        std::uint32_t offset = 0;
        std::uint32_t width = 0;
        bool is_signed = false;
        std::string name;
        std::string type;
        std::string unique;
    };

    struct BitfieldRecord {
        const clang::RecordDecl* decl = nullptr;
        std::string c_type;
        std::vector<BitfieldField> fields;
    };

    struct RecordEntry {
        const clang::RecordDecl* decl = nullptr;
        std::string preferred;
        std::string name;
        bool emit = false;
    };

    struct AliasEntry {
        const clang::TypedefNameDecl* decl = nullptr;
        std::string name;
        bool emit = false;
    };

    struct ConstantEntry {
        std::string name;
        std::string output_name;
        std::string metadata;
        std::uint64_t bits = 0;
        ConstantType type = ConstantType::Int;
        bool emit = false;
    };

    enum class MacroKind : std::uint8_t {
        Integer,
        Float64,
        Float32,
        Text,
    };

    struct MacroEntry {
        std::string name;
        std::string output_name;
        const clang::MacroInfo* info = nullptr;
        MacroKind kind = MacroKind::Integer;
        std::uint64_t bits = 0;
        ConstantType type = ConstantType::Int;
        double number = 0.0;
        std::string text;
        bool emit = false;
        bool resolved = false;
    };

    struct FunctionMacroEntry {
        std::string name;
        std::string output_name;
        const clang::MacroInfo* info = nullptr;
        std::vector<std::string> params;
        std::string expression;
        bool returns_bool = false;
        bool emit = false;
    };

    [[nodiscard]] std::string_view mapped_name(std::string_view name) const;

    void collect(clang::DeclContext* context);
    void register_record(const clang::RecordDecl* decl, std::string preferred = {});
    void register_enum(const clang::EnumDecl* decl);
    void register_alias(const clang::TypedefNameDecl* decl);
    void register_function(const clang::FunctionDecl* decl);
    void register_variable(const clang::VarDecl* decl);
    void register_macros();

    void assign_names();
    void assign_functions();
    void assign_variables();
    void assign_constants();
    void assign_records();
    void assign_aliases();
    void assign_macros();
    void assign_function_macros();

    void emit();
    void emit_records();
    void emit_aliases();
    void emit_constants();
    void emit_functions();
    void emit_variables();
    void emit_macros();
    void emit_function_macros();
    void emit_interp_function(
        const clang::FunctionDecl* function,
        std::string_view name,
        std::string_view symbol
    );
    void emit_interp_variable(const clang::VarDecl* variable, std::string_view name);

    [[nodiscard]] bool map_type(clang::QualType type, std::string& out) const;
    [[nodiscard]] bool map_global(clang::QualType type, std::string& out) const;
    [[nodiscard]] bool
    map_function_type(const clang::FunctionProtoType* type, std::string& out) const;
    [[nodiscard]] bool record_emittable(const clang::RecordDecl* decl) const;
    [[nodiscard]] bool bitfield_record(const clang::RecordDecl* decl, BitfieldRecord& out);
    [[nodiscard]] std::string c_record_type(const clang::RecordDecl* decl) const;
    void emit_bitfields(const RecordEntry& record, const BitfieldRecord& bitfields);
    [[nodiscard]] std::string
    bitfield_unique(std::string_view c_type, std::string_view field) const;
    [[nodiscard]] bool function_supported(const clang::FunctionDecl* decl) const;
    [[nodiscard]] bool interp_wrapper_supported(const clang::FunctionDecl* decl) const;
    [[nodiscard]] bool has_function_type(clang::QualType type, int depth) const;
    [[nodiscard]] std::string c_type(clang::QualType type) const;
    [[nodiscard]] std::string wrapper_symbol(std::string_view name) const;
    [[nodiscard]] bool boundary_supported(clang::QualType type) const;
    [[nodiscard]] std::string record_name(const clang::RecordDecl* decl) const;
    [[nodiscard]] std::string field_name(const clang::FieldDecl* field) const;

    [[nodiscard]] static std::string_view constant_type_name(ConstantType type);
    [[nodiscard]] static std::string constant_value(std::uint64_t bits, ConstantType type);

    clang::ASTContext& context_;
    const clang::Preprocessor& preprocessor_;
    std::string& out_;
    std::string& accessor_decls_;
    std::string& accessor_defs_;
    std::vector<InterpWrapper>& interp_wrappers_;
    std::string module_;
    std::string_view header_;
    std::string_view strip_prefix_;
    std::vector<std::string> limitations_;

    std::vector<RecordEntry> records_;
    std::unordered_map<const clang::RecordDecl*, std::size_t> record_index_;
    std::vector<AliasEntry> aliases_;
    std::unordered_map<const clang::TypedefNameDecl*, std::size_t> alias_index_;
    std::vector<const clang::FunctionDecl*> functions_;
    std::unordered_map<const clang::FunctionDecl*, std::string> function_names_;
    std::vector<const clang::VarDecl*> variables_;
    std::unordered_map<const clang::VarDecl*, std::string> variable_names_;
    std::vector<ConstantEntry> constants_;
    std::unordered_map<std::string, std::size_t> constant_index_;
    std::vector<MacroEntry> macros_;
    std::vector<FunctionMacroEntry> function_macros_;

    std::unordered_set<std::string> used_;
    mutable std::unordered_map<const clang::RecordDecl*, bool> emittable_;
    mutable std::unordered_set<const clang::RecordDecl*> checking_;
};

}
