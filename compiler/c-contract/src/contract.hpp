#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mosaic::c_contract {

// NOTE: .mosc grammar:
//   file := contract*
//   contract := "contract" ident "{" (metadata | constant | fn)* "}"
//   metadata := ("source" | "version" | "target" | "reviewed_by" | "evidence") string ";"
//             | "provenance" ("reviewed" | "inferred") ";"
//   constant := "constant" ident "=" integer ";"
//   fn := "fn" ident "{" (arg | result | requires | ensures)* "}"
//   fact := role ("(" param ("," param)* ")")?
//   cond := comparisons over result | arg(n) | *arg(n) | null | integer | constant, with !, &&, ||
//   effect := ("owns" | "releases" | "frees" | "closed" | "still_open" | "initializes") "(" place
//   ")" place := result | arg(n) | *arg(n)

enum class Provenance : std::uint8_t {
    Inferred,
    Reviewed,
};

enum class Role : std::uint8_t {
    Borrowed,
    BorrowedHandle,
    BorrowedExclusiveHandle,
    OwnedHandle,
    OutHandle,
    OutNullableHandle,
    OutPointer,
    OutInitialized,
    CString,
    CStringView,
    StatusCode,
    Scalar,
    RawPointer,
    Void,
};

enum class EffectKind : std::uint8_t {
    Owns,
    Releases,
    Closed,
    StillOpen,
    Initializes,
};

enum class PlaceKind : std::uint8_t {
    Result,
    Arg,
    DerefArg,
};

struct Place {
    PlaceKind kind = PlaceKind::Result;
    int index = -1;

    [[nodiscard]] std::string canonical() const;
    auto operator<=>(const Place&) const = default;
};

enum class CompareOp : std::uint8_t {
    Eq,
    Ne,
    Lt,
    Le,
    Gt,
    Ge,
};

enum class ValueKind : std::uint8_t {
    Null,
    Integer,
    Constant,
    Result,
    Arg,
    DerefArg,
};

struct Value {
    ValueKind kind = ValueKind::Null;
    long long integer = 0;
    std::string name;
    int arg = -1;

    [[nodiscard]] std::string canonical() const;
    auto operator<=>(const Value&) const = default;
};

struct Condition {
    enum class Kind : std::uint8_t {
        True,
        Compare,
        Not,
        And,
        Or,
    };

    Kind kind = Kind::True;
    CompareOp op = CompareOp::Eq;
    Value left;
    Value right;
    std::vector<Condition> children;

    [[nodiscard]] std::string canonical() const;
    [[nodiscard]] bool is_trivial_true() const {
        return kind == Kind::True;
    }
};

struct ArgFact {
    Role role = Role::Scalar;
    std::vector<std::string> params;

    [[nodiscard]] std::string canonical() const;
    auto operator<=>(const ArgFact&) const = default;
};

struct Clause {
    Condition condition;
    EffectKind effect = EffectKind::Owns;
    Place place;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
    std::uint32_t offset = 0;
    std::uint32_t length = 0;

    [[nodiscard]] std::string canonical() const;
};

struct FunctionContract {
    std::string name;
    std::vector<ArgFact> args;
    ArgFact result;
    std::vector<Clause> preconditions;
    std::vector<Clause> ensures;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
    std::uint32_t offset = 0;
    std::uint32_t length = 0;

    [[nodiscard]] std::string canonical() const;
    [[nodiscard]] bool has_conditional_release() const;
};

struct Constant {
    std::string name;
    long long value = 0;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
    std::uint32_t offset = 0;
    std::uint32_t length = 0;
};

struct Contract {
    std::string name;
    std::string source;
    std::string version;
    std::string target;
    Provenance provenance = Provenance::Inferred;
    std::string reviewed_by;
    std::string evidence;
    std::vector<Constant> constants;
    std::vector<FunctionContract> functions;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
    std::uint32_t offset = 0;
    std::uint32_t length = 0;

    [[nodiscard]] std::string canonical() const;
    [[nodiscard]] std::string hash() const;
};

struct Diagnostic {
    enum class Severity : std::uint8_t {
        Error,
        Warning,
        Note,
    };

    Severity severity = Severity::Error;
    std::string code;
    std::string file;
    std::string message;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
    std::uint32_t offset = 0;
    std::uint32_t length = 0;
};

struct LoadedContract {
    Contract contract;
    std::string path;
    std::string hash;
};

struct ContractSet {
    std::vector<LoadedContract> contracts;
    std::vector<Diagnostic> diagnostics;

    [[nodiscard]] bool has_errors() const;
};

struct SourceText {
    std::string path;
    std::string text;
};

[[nodiscard]] const char* provenance_name(Provenance provenance);
[[nodiscard]] const char* role_name(Role role);
[[nodiscard]] const char* effect_kind_name(EffectKind effect);
[[nodiscard]] const char* severity_name(Diagnostic::Severity severity);
[[nodiscard]] std::string_view severity_label(Diagnostic::Severity severity);

std::optional<Provenance> parse_provenance(std::string_view text);
std::optional<Role> parse_role(std::string_view text);
std::optional<EffectKind> parse_effect_kind(std::string_view text);

std::vector<Contract> parse_contract_file(
    std::string_view path,
    std::string_view text,
    std::vector<Diagnostic>& diagnostics
);

ContractSet resolve_contracts(const std::vector<SourceText>& sources);
ContractSet load_contract_files(const std::vector<std::string>& paths);

const FunctionContract* find_function(
    const ContractSet& set,
    std::string_view name,
    const LoadedContract** owner = nullptr
);

std::string emit_contract(const Contract& contract);

}
