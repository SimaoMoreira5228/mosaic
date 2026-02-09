#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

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
        std::string& out
    );

    void run();

  private:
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
        const clang::MacroInfo* info = nullptr;
        MacroKind kind = MacroKind::Integer;
        std::uint64_t bits = 0;
        ConstantType type = ConstantType::Int;
        double number = 0.0;
        std::string text;
        bool emit = false;
        bool resolved = false;
    };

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

    void emit();
    void emit_records();
    void emit_aliases();
    void emit_constants();
    void emit_functions();
    void emit_variables();
    void emit_macros();

    [[nodiscard]] bool map_type(clang::QualType type, std::string& out) const;
    [[nodiscard]] bool map_global(clang::QualType type, std::string& out) const;
    [[nodiscard]] bool
    map_function_type(const clang::FunctionProtoType* type, std::string& out) const;
    [[nodiscard]] bool record_emittable(const clang::RecordDecl* decl) const;
    [[nodiscard]] bool function_supported(const clang::FunctionDecl* decl) const;
    [[nodiscard]] bool boundary_supported(clang::QualType type) const;
    [[nodiscard]] std::string record_name(const clang::RecordDecl* decl) const;
    [[nodiscard]] std::string field_name(const clang::FieldDecl* field) const;

    [[nodiscard]] static std::string_view constant_type_name(ConstantType type);
    [[nodiscard]] static std::string constant_value(std::uint64_t bits, ConstantType type);

    clang::ASTContext& context_;
    const clang::Preprocessor& preprocessor_;
    std::string& out_;

    std::vector<RecordEntry> records_;
    std::unordered_map<const clang::RecordDecl*, std::size_t> record_index_;
    std::vector<AliasEntry> aliases_;
    std::unordered_map<const clang::TypedefNameDecl*, std::size_t> alias_index_;
    std::vector<const clang::FunctionDecl*> functions_;
    std::vector<const clang::VarDecl*> variables_;
    std::vector<ConstantEntry> constants_;
    std::unordered_map<std::string, std::size_t> constant_index_;
    std::vector<MacroEntry> macros_;

    std::unordered_set<std::string> used_;
    mutable std::unordered_map<const clang::RecordDecl*, bool> emittable_;
    mutable std::unordered_set<const clang::RecordDecl*> checking_;
};

}
