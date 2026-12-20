#include "validate.hpp"

#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "lexer.hpp"

namespace mosaic::c_contract {

namespace {

void validate_condition(
    const Condition& condition,
    std::string_view file,
    std::vector<Diagnostic>& diagnostics,
    const std::map<std::string, long long>& constants,
    std::size_t arg_count,
    std::uint32_t line,
    std::uint32_t column,
    std::uint32_t offset,
    std::uint32_t length
) {
    auto check_value = [&](const Value& value) {
        if (value.kind == ValueKind::Constant && !constants.contains(value.name)) {
            add_diagnostic(
                diagnostics,
                Diagnostic::Severity::Error,
                "E-CONTRACT-UNKNOWN-CONSTANT",
                std::string(file),
                offset,
                length,
                line,
                column,
                std::format("condition references undeclared constant `{}`", value.name)
            );
        }
        if ((value.kind == ValueKind::Arg || value.kind == ValueKind::DerefArg) &&
            (value.arg < 0 || static_cast<std::size_t>(value.arg) >= arg_count)) {
            add_diagnostic(
                diagnostics,
                Diagnostic::Severity::Error,
                "E-CONTRACT-ARG-INDEX",
                std::string(file),
                offset,
                length,
                line,
                column,
                std::format("condition references undeclared arg({})", value.arg)
            );
        }
    };
    switch (condition.kind) {
    case Condition::Kind::True:
        return;
    case Condition::Kind::Compare:
        check_value(condition.left);
        check_value(condition.right);
        return;
    case Condition::Kind::Not:
    case Condition::Kind::And:
    case Condition::Kind::Or:
        for (const Condition& child : condition.children) {
            validate_condition(
                child,
                file,
                diagnostics,
                constants,
                arg_count,
                line,
                column,
                offset,
                length
            );
        }
        return;
    }
}

}

std::optional<std::string> check_role_shape(const ArgFact& fact, bool result) {
    if (result && fact.role == Role::Void && !fact.params.empty()) {
        return std::string("`void` takes no parameters");
    }
    const bool handle_role = fact.role == Role::BorrowedHandle ||
        fact.role == Role::BorrowedExclusiveHandle || fact.role == Role::OwnedHandle ||
        fact.role == Role::OutHandle || fact.role == Role::OutNullableHandle ||
        fact.role == Role::OutInitialized;
    if (handle_role && fact.params.size() != 1) {
        return std::format("`{}` needs exactly one handle type parameter", role_name(fact.role));
    }
    if (fact.role == Role::OutPointer && fact.params.size() > 1) {
        return std::string("`out_pointer` takes at most one parameter");
    }
    if (fact.role == Role::RawPointer && fact.params.size() > 1) {
        return std::string("`raw_pointer` takes at most one parameter");
    }
    if ((fact.role == Role::Borrowed || fact.role == Role::StatusCode ||
         fact.role == Role::Scalar) &&
        fact.params.size() > 1) {
        return std::format("`{}` takes at most one parameter", role_name(fact.role));
    }
    if ((fact.role == Role::CString || fact.role == Role::CStringView) && fact.params.size() > 3) {
        return std::format("`{}` takes at most three parameters", role_name(fact.role));
    }
    return std::nullopt;
}

void validate_contract(
    const Contract& contract,
    std::string_view file,
    std::vector<Diagnostic>& diagnostics
) {
    std::map<std::string, long long> constants;
    for (const Constant& constant : contract.constants) {
        constants.emplace(constant.name, constant.value);
    }
    for (const FunctionContract& function : contract.functions) {
        const std::size_t arg_count = function.args.size();
        auto check_clause = [&](const Clause& clause) {
            validate_condition(
                clause.condition,
                file,
                diagnostics,
                constants,
                arg_count,
                clause.line,
                clause.column,
                clause.offset,
                clause.length
            );
            if ((clause.place.kind == PlaceKind::Arg || clause.place.kind == PlaceKind::DerefArg) &&
                (clause.place.index < 0 ||
                 static_cast<std::size_t>(clause.place.index) >= arg_count)) {
                add_diagnostic(
                    diagnostics,
                    Diagnostic::Severity::Error,
                    "E-CONTRACT-ARG-INDEX",
                    std::string(file),
                    clause.offset,
                    clause.length,
                    clause.line,
                    clause.column,
                    std::format(
                        "effect in `{}` references undeclared arg({})",
                        function.name,
                        clause.place.index
                    )
                );
            }
        };
        for (const Clause& clause : function.preconditions) {
            check_clause(clause);
        }
        for (const Clause& clause : function.ensures) {
            check_clause(clause);
        }
    }
}

}
