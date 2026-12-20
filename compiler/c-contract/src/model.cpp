#include "contract.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "sha256.hpp"

namespace mosaic::c_contract {

namespace {

void append_field(std::string& out, std::string_view label, std::string_view value) {
    out += label;
    out += '=';
    out += std::to_string(value.size());
    out += ':';
    out += value;
    out += ';';
}

std::string quote_value(std::string_view value) {
    std::string out = "\"";
    for (const char character : value) {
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

std::string compare_name(CompareOp op) {
    switch (op) {
    case CompareOp::Eq:
        return "==";
    case CompareOp::Ne:
        return "!=";
    case CompareOp::Lt:
        return "<";
    case CompareOp::Le:
        return "<=";
    case CompareOp::Gt:
        return ">";
    case CompareOp::Ge:
        return ">=";
    }
    return "==";
}

std::string condition_canonical(const Condition& condition) {
    switch (condition.kind) {
    case Condition::Kind::True:
        return "true";
    case Condition::Kind::Compare:
        return "(" + condition.left.canonical() + compare_name(condition.op) +
            condition.right.canonical() + ")";
    case Condition::Kind::Not:
        return "!" + condition_canonical(condition.children.front());
    case Condition::Kind::And:
    case Condition::Kind::Or: {
        std::string out = "(";
        const char* separator = condition.kind == Condition::Kind::And ? "&&" : "||";
        for (std::size_t index = 0; index < condition.children.size(); ++index) {
            if (index != 0) {
                out += separator;
            }
            out += condition_canonical(condition.children[index]);
        }
        out += ")";
        return out;
    }
    }
    return "true";
}

std::vector<std::string>
sorted_clauses(const std::vector<Clause>& clauses, bool include_conditions) {
    std::vector<std::string> out;
    out.reserve(clauses.size());
    for (const Clause& clause : clauses) {
        out.push_back(
            include_conditions ? clause.canonical()
                               : std::string(effect_kind_name(clause.effect)) + "(" +
                    clause.place.canonical() + ")"
        );
    }
    std::ranges::sort(out);
    return out;
}

}

std::string Place::canonical() const {
    switch (kind) {
    case PlaceKind::Result:
        return "result";
    case PlaceKind::Arg:
        return "arg(" + std::to_string(index) + ")";
    case PlaceKind::DerefArg:
        return "*arg(" + std::to_string(index) + ")";
    }
    return "result";
}

std::string Value::canonical() const {
    switch (kind) {
    case ValueKind::Null:
        return "null";
    case ValueKind::Integer:
        return std::to_string(integer);
    case ValueKind::Constant:
        return name;
    case ValueKind::Result:
        return "result";
    case ValueKind::Arg:
        return "arg(" + std::to_string(arg) + ")";
    case ValueKind::DerefArg:
        return "*arg(" + std::to_string(arg) + ")";
    }
    return "null";
}

std::string Condition::canonical() const {
    return condition_canonical(*this);
}

std::string ArgFact::canonical() const {
    std::string out = role_name(role);
    if (!params.empty()) {
        out += '(';
        for (std::size_t index = 0; index < params.size(); ++index) {
            if (index != 0) {
                out += ',';
            }
            out += quote_value(params[index]);
        }
        out += ')';
    }
    return out;
}

std::string Clause::canonical() const {
    return condition.canonical() + "->" + effect_kind_name(effect) + "(" + place.canonical() + ")";
}

std::string FunctionContract::canonical() const {
    std::string out;
    append_field(out, "fn", name);
    std::string args_text;
    for (std::size_t index = 0; index < args.size(); ++index) {
        args_text += std::to_string(index);
        args_text += ':';
        args_text += args[index].canonical();
        args_text += ';';
    }
    append_field(out, "args", args_text);
    append_field(out, "result", result.canonical());
    std::string requires_text;
    for (const std::string& clause : sorted_clauses(preconditions, true)) {
        append_field(requires_text, "req", clause);
    }
    append_field(out, "requires", requires_text);
    std::string ensures_text;
    for (const std::string& clause : sorted_clauses(ensures, true)) {
        append_field(ensures_text, "ens", clause);
    }
    append_field(out, "ensures", ensures_text);
    return out;
}

bool FunctionContract::has_conditional_release() const {
    bool has_closed = false;
    bool has_still_open = false;
    for (const Clause& clause : ensures) {
        if (clause.effect == EffectKind::Closed) {
            has_closed = true;
        }
        if (clause.effect == EffectKind::StillOpen) {
            has_still_open = true;
        }
        if (clause.effect == EffectKind::Releases && !clause.condition.is_trivial_true()) {
            return true;
        }
    }
    return has_closed || has_still_open;
}

std::string Contract::canonical() const {
    std::string out;
    append_field(out, "contract", name);
    append_field(out, "provenance", provenance_name(provenance));
    append_field(out, "source", source);
    append_field(out, "version", version);
    append_field(out, "target", target);
    append_field(out, "reviewed_by", reviewed_by);
    append_field(out, "evidence", evidence);

    std::vector<const Constant*> constants_order;
    constants_order.reserve(constants.size());
    for (const Constant& constant : constants) {
        constants_order.push_back(&constant);
    }
    std::ranges::sort(constants_order, [](const Constant* left, const Constant* right) {
        if (left->name != right->name) {
            return left->name < right->name;
        }
        return left->value < right->value;
    });
    std::string constants_text;
    for (const Constant* constant : constants_order) {
        append_field(constants_text, constant->name, std::to_string(constant->value));
    }
    append_field(out, "constants", constants_text);

    std::vector<const FunctionContract*> functions_order;
    functions_order.reserve(functions.size());
    for (const FunctionContract& function : functions) {
        functions_order.push_back(&function);
    }
    std::ranges::sort(
        functions_order,
        [](const FunctionContract* left, const FunctionContract* right) {
            return left->name < right->name;
        }
    );
    std::string functions_text;
    for (const FunctionContract* function : functions_order) {
        append_field(functions_text, function->name, function->canonical());
    }
    append_field(out, "functions", functions_text);
    return out;
}

std::string Contract::hash() const {
    const std::string canonical_text = canonical();
    const auto bytes = std::span<const std::byte>(
        reinterpret_cast<const std::byte*>(canonical_text.data()),
        canonical_text.size()
    );
    return base::sha256_hex(bytes);
}

const char* provenance_name(Provenance provenance) {
    return provenance == Provenance::Reviewed ? "reviewed" : "inferred";
}

const char* role_name(Role role) {
    switch (role) {
    case Role::Borrowed:
        return "borrowed";
    case Role::BorrowedHandle:
        return "borrowed_handle";
    case Role::BorrowedExclusiveHandle:
        return "borrowed_exclusive_handle";
    case Role::OwnedHandle:
        return "owned_handle";
    case Role::OutHandle:
        return "out_handle";
    case Role::OutNullableHandle:
        return "out_nullable_handle";
    case Role::OutPointer:
        return "out_pointer";
    case Role::OutInitialized:
        return "out_initialized";
    case Role::CString:
        return "c_string";
    case Role::CStringView:
        return "c_string_view";
    case Role::StatusCode:
        return "status_code";
    case Role::Scalar:
        return "scalar";
    case Role::RawPointer:
        return "raw_pointer";
    case Role::Void:
        return "void";
    }
    return "scalar";
}

const char* effect_kind_name(EffectKind effect) {
    switch (effect) {
    case EffectKind::Owns:
        return "owns";
    case EffectKind::Releases:
        return "releases";
    case EffectKind::Closed:
        return "closed";
    case EffectKind::StillOpen:
        return "still_open";
    case EffectKind::Initializes:
        return "initializes";
    }
    return "owns";
}

const char* severity_name(Diagnostic::Severity severity) {
    switch (severity) {
    case Diagnostic::Severity::Error:
        return "error";
    case Diagnostic::Severity::Warning:
        return "warning";
    case Diagnostic::Severity::Note:
        return "note";
    }
    return "error";
}

std::string_view severity_label(Diagnostic::Severity severity) {
    switch (severity) {
    case Diagnostic::Severity::Error:
        return "E-CONTRACT";
    case Diagnostic::Severity::Warning:
        return "W-CONTRACT";
    case Diagnostic::Severity::Note:
        return "N-CONTRACT";
    }
    return "E-CONTRACT";
}

std::optional<Provenance> parse_provenance(std::string_view text) {
    if (text == "reviewed") {
        return Provenance::Reviewed;
    }
    if (text == "inferred") {
        return Provenance::Inferred;
    }
    return std::nullopt;
}

std::optional<Role> parse_role(std::string_view text) {
    static constexpr std::array roles{
        Role::Borrowed,
        Role::BorrowedHandle,
        Role::BorrowedExclusiveHandle,
        Role::OwnedHandle,
        Role::OutHandle,
        Role::OutNullableHandle,
        Role::OutPointer,
        Role::OutInitialized,
        Role::CString,
        Role::CStringView,
        Role::StatusCode,
        Role::Scalar,
        Role::RawPointer,
        Role::Void,
    };
    for (const Role role : roles) {
        if (text == role_name(role)) {
            return role;
        }
    }
    return std::nullopt;
}

std::optional<EffectKind> parse_effect_kind(std::string_view text) {
    if (text == "owns") {
        return EffectKind::Owns;
    }
    if (text == "releases" || text == "frees") {
        return EffectKind::Releases;
    }
    if (text == "closed") {
        return EffectKind::Closed;
    }
    if (text == "still_open") {
        return EffectKind::StillOpen;
    }
    if (text == "initializes") {
        return EffectKind::Initializes;
    }
    return std::nullopt;
}

bool ContractSet::has_errors() const {
    return std::ranges::any_of(diagnostics, [](const Diagnostic& diagnostic) {
        return diagnostic.severity == Diagnostic::Severity::Error;
    });
}

}
