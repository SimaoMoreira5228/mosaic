#include "contract.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lexer.hpp"
#include "validate.hpp"

namespace mosaic::c_contract {

namespace {

class Parser {
  public:
    Parser(std::string_view file, std::vector<Token> tokens, std::vector<Diagnostic>& diagnostics) :
        file_(file), tokens_(std::move(tokens)), diagnostics_(diagnostics) {
    }

    std::vector<Contract> run() {
        std::vector<Contract> contracts;
        std::set<std::string> names;
        while (!at(TokenKind::End)) {
            Contract contract;
            if (!parse_contract(contract)) {
                break;
            }
            if (!names.insert(contract.name).second) {
                error(
                    current(),
                    "E-CONTRACT-DUPLICATE",
                    std::format("duplicate contract `{}` in this file", contract.name)
                );
                continue;
            }
            contracts.push_back(std::move(contract));
            if (failed_) {
                break;
            }
        }
        return contracts;
    }

  private:
    const Token& current() const {
        return tokens_[index_];
    }

    const Token& previous() const {
        return tokens_[index_ == 0 ? 0 : index_ - 1];
    }

    bool at(TokenKind kind) const {
        return current().kind == kind;
    }

    const Token& advance() {
        if (index_ + 1 < tokens_.size()) {
            ++index_;
        }
        return previous();
    }

    bool match(TokenKind kind) {
        if (!at(kind)) {
            return false;
        }
        advance();
        return true;
    }

    bool expect(TokenKind kind, std::string_view what) {
        if (at(kind)) {
            advance();
            return true;
        }
        error(current(), "E-CONTRACT-SYNTAX", std::format("expected {}", what));
        return false;
    }

    void error(const Token& token, std::string code, std::string message) {
        add_diagnostic(
            diagnostics_,
            Diagnostic::Severity::Error,
            std::move(code),
            std::string(file_),
            token.offset,
            token.length,
            token.line,
            token.column,
            std::move(message)
        );
    }

    void warning(const Token& token, std::string code, std::string message) {
        add_diagnostic(
            diagnostics_,
            Diagnostic::Severity::Warning,
            std::move(code),
            std::string(file_),
            token.offset,
            token.length,
            token.line,
            token.column,
            std::move(message)
        );
    }

    bool expect_ident(std::string& out) {
        if (!at(TokenKind::Ident)) {
            error(current(), "E-CONTRACT-SYNTAX", "expected identifier");
            return false;
        }
        out = advance().text;
        return true;
    }

    bool parse_contract(Contract& contract) {
        const Token& keyword = current();
        if (!at(TokenKind::Ident) || current().text != "contract") {
            error(current(), "E-CONTRACT-SYNTAX", "expected `contract`");
            return false;
        }
        advance();
        contract.line = keyword.line;
        contract.column = keyword.column;
        contract.offset = keyword.offset;
        contract.length = keyword.length;
        if (!expect_ident(contract.name)) {
            return false;
        }
        if (!expect(TokenKind::LBrace, "`{` after contract name")) {
            return false;
        }

        bool seen_source = false;
        bool seen_version = false;
        bool seen_target = false;
        bool seen_provenance = false;
        bool seen_reviewed_by = false;
        bool seen_evidence = false;
        while (!at(TokenKind::RBrace) && !at(TokenKind::End)) {
            if (!at(TokenKind::Ident)) {
                error(current(), "E-CONTRACT-SYNTAX", "expected contract member");
                return false;
            }
            const Token member = advance();
            if (member.text == "source" || member.text == "version" || member.text == "target" ||
                member.text == "reviewed_by" || member.text == "evidence") {
                if (!at(TokenKind::String)) {
                    error(current(), "E-CONTRACT-SYNTAX", "expected string literal");
                    return false;
                }
                const Token value = advance();
                if (!expect(TokenKind::Semi, "`;` after metadata value")) {
                    return false;
                }
                bool* seen = nullptr;
                std::string* target = nullptr;
                if (member.text == "source") {
                    seen = &seen_source;
                    target = &contract.source;
                } else if (member.text == "version") {
                    seen = &seen_version;
                    target = &contract.version;
                } else if (member.text == "target") {
                    seen = &seen_target;
                    target = &contract.target;
                } else if (member.text == "reviewed_by") {
                    seen = &seen_reviewed_by;
                    target = &contract.reviewed_by;
                } else {
                    seen = &seen_evidence;
                    target = &contract.evidence;
                }
                if (*seen) {
                    error(
                        member,
                        "E-CONTRACT-DUPLICATE",
                        std::format("duplicate `{}` metadata", member.text)
                    );
                    continue;
                }
                *seen = true;
                *target = value.text;
                continue;
            }
            if (member.text == "provenance") {
                if (seen_provenance) {
                    error(member, "E-CONTRACT-DUPLICATE", "duplicate `provenance` metadata");
                }
                seen_provenance = true;
                std::string value;
                if (!expect_ident(value)) {
                    return false;
                }
                if (const auto parsed = parse_provenance(value)) {
                    contract.provenance = *parsed;
                } else {
                    error(
                        previous(),
                        "E-CONTRACT-BAD-PROVENANCE",
                        std::format(
                            "unknown provenance `{}` (expected `reviewed` or `inferred`)",
                            value
                        )
                    );
                }
                if (!expect(TokenKind::Semi, "`;` after provenance")) {
                    return false;
                }
                continue;
            }
            if (member.text == "constant") {
                Constant constant;
                constant.line = member.line;
                constant.column = member.column;
                constant.offset = member.offset;
                constant.length = member.length;
                if (!expect_ident(constant.name)) {
                    return false;
                }
                if (!expect(TokenKind::Eq, "`=` after constant name")) {
                    return false;
                }
                if (!at(TokenKind::Integer)) {
                    error(current(), "E-CONTRACT-SYNTAX", "expected integer constant value");
                    return false;
                }
                constant.value = advance().integer;
                if (!expect(TokenKind::Semi, "`;` after constant")) {
                    return false;
                }
                const auto found =
                    std::ranges::find_if(contract.constants, [&](const Constant& existing) {
                        return existing.name == constant.name;
                    });
                if (found != contract.constants.end()) {
                    error(
                        member,
                        "E-CONTRACT-DUPLICATE",
                        std::format(
                            "duplicate constant `{}` in contract `{}`",
                            constant.name,
                            contract.name
                        )
                    );
                    continue;
                }
                contract.constants.push_back(std::move(constant));
                continue;
            }
            if (member.text == "fn") {
                FunctionContract function;
                if (!parse_function(member, function)) {
                    return false;
                }
                const auto found =
                    std::ranges::find_if(contract.functions, [&](const FunctionContract& existing) {
                        return existing.name == function.name;
                    });
                if (found != contract.functions.end()) {
                    error(
                        member,
                        "E-CONTRACT-DUPLICATE",
                        std::format(
                            "duplicate function `{}` in contract `{}`",
                            function.name,
                            contract.name
                        )
                    );
                    continue;
                }
                contract.functions.push_back(std::move(function));
                continue;
            }
            error(
                member,
                "E-CONTRACT-SYNTAX",
                std::format("unknown contract member `{}`", member.text)
            );
            return false;
        }
        if (!expect(TokenKind::RBrace, "`}` after contract body")) {
            return false;
        }
        if (contract.functions.empty()) {
            warning(
                keyword,
                "W-CONTRACT-EMPTY",
                std::format("contract `{}` declares no functions", contract.name)
            );
        }
        validate_contract(contract, file_, diagnostics_);
        return !failed_;
    }

    bool parse_function(const Token& keyword, FunctionContract& function) {
        function.line = keyword.line;
        function.column = keyword.column;
        function.offset = keyword.offset;
        function.length = keyword.length;
        if (!expect_ident(function.name)) {
            return false;
        }
        if (!expect(TokenKind::LBrace, "`{` after function name")) {
            return false;
        }

        std::map<int, ArgFact> args;
        std::map<int, Token> arg_tokens;
        bool has_result = false;
        while (!at(TokenKind::RBrace) && !at(TokenKind::End)) {
            if (!at(TokenKind::Ident)) {
                error(current(), "E-CONTRACT-SYNTAX", "expected function clause");
                return false;
            }
            const Token member = advance();
            if (member.text == "arg") {
                if (!expect(TokenKind::LParen, "`(` after `arg`")) {
                    return false;
                }
                if (!at(TokenKind::Integer) || current().integer < 0) {
                    error(current(), "E-CONTRACT-SYNTAX", "expected non-negative argument index");
                    return false;
                }
                const int index = static_cast<int>(advance().integer);
                if (!expect(TokenKind::RParen, "`)` after argument index")) {
                    return false;
                }
                if (!expect(TokenKind::Colon, "`:` after argument index")) {
                    return false;
                }
                ArgFact fact;
                if (!parse_fact(fact, false)) {
                    return false;
                }
                if (!expect(TokenKind::Semi, "`;` after argument fact")) {
                    return false;
                }
                if (!args.emplace(index, std::move(fact)).second) {
                    error(
                        member,
                        "E-CONTRACT-DUPLICATE",
                        std::format(
                            "duplicate argument index {} in function `{}`",
                            index,
                            function.name
                        )
                    );
                }
                arg_tokens.emplace(index, member);
                continue;
            }
            if (member.text == "result") {
                if (has_result) {
                    error(member, "E-CONTRACT-DUPLICATE", "duplicate `result` declaration");
                }
                has_result = true;
                if (!expect(TokenKind::Colon, "`:` after `result`")) {
                    return false;
                }
                if (!parse_fact(function.result, true)) {
                    return false;
                }
                if (!expect(TokenKind::Semi, "`;` after result fact")) {
                    return false;
                }
                continue;
            }
            if (member.text == "requires" || member.text == "ensures") {
                Clause clause;
                clause.line = member.line;
                clause.column = member.column;
                clause.offset = member.offset;
                clause.length = member.length;
                if (!expect(TokenKind::LParen, "`(` before condition")) {
                    return false;
                }
                if (!parse_condition(clause.condition)) {
                    return false;
                }
                if (!expect(TokenKind::RParen, "`)` after condition")) {
                    return false;
                }
                if (!expect(TokenKind::Colon, "`:` after condition")) {
                    return false;
                }
                if (!parse_effect(clause.effect, clause.place)) {
                    return false;
                }
                if (!expect(TokenKind::Semi, "`;` after effect")) {
                    return false;
                }
                auto& clauses =
                    member.text == "requires" ? function.preconditions : function.ensures;
                const std::string canonical = clause.canonical();
                bool duplicate = false;
                for (const Clause& existing : clauses) {
                    if (existing.canonical() == canonical) {
                        duplicate = true;
                        break;
                    }
                }
                if (duplicate) {
                    error(
                        member,
                        "E-CONTRACT-DUPLICATE",
                        std::format(
                            "duplicate {} clause in function `{}`",
                            member.text,
                            function.name
                        )
                    );
                    continue;
                }
                clauses.push_back(std::move(clause));
                continue;
            }
            error(
                member,
                "E-CONTRACT-SYNTAX",
                std::format("unknown function member `{}`", member.text)
            );
            return false;
        }
        if (!expect(TokenKind::RBrace, "`}` after function body")) {
            return false;
        }
        if (!has_result) {
            error(keyword, "E-CONTRACT-MISSING-RESULT", "function contract needs a `result` line");
            return false;
        }
        if (!args.empty()) {
            const int last = args.rbegin()->first;
            for (int index = 0; index <= last; ++index) {
                if (!args.contains(index)) {
                    error(
                        keyword,
                        "E-CONTRACT-ARG-GAP",
                        std::format(
                            "argument indices in `{}` must be contiguous from 0; missing {}",
                            function.name,
                            index
                        )
                    );
                    return false;
                }
                function.args.push_back(args[index]);
            }
        }
        return true;
    }

    bool parse_fact(ArgFact& fact, bool result) {
        if (!at(TokenKind::Ident)) {
            error(current(), "E-CONTRACT-SYNTAX", "expected role name");
            return false;
        }
        const Token role_token = advance();
        const auto role = parse_role(role_token.text);
        if (!role) {
            error(
                role_token,
                "E-CONTRACT-UNKNOWN-ROLE",
                std::format("unknown role `{}`", role_token.text)
            );
            return false;
        }
        fact.role = *role;
        if (match(TokenKind::LParen)) {
            if (!at(TokenKind::RParen)) {
                while (true) {
                    if (at(TokenKind::Ident) || at(TokenKind::String) || at(TokenKind::Integer)) {
                        fact.params.push_back(advance().text);
                    } else {
                        error(current(), "E-CONTRACT-SYNTAX", "expected role parameter");
                        return false;
                    }
                    if (!match(TokenKind::Comma)) {
                        break;
                    }
                }
            }
            if (!expect(TokenKind::RParen, "`)` after role parameters")) {
                return false;
            }
        }
        if (const std::optional<std::string> shape = check_role_shape(fact, result)) {
            error(role_token, "E-CONTRACT-BAD-ROLE", *shape);
            return false;
        }
        return true;
    }

    bool parse_value(Value& value) {
        if (at(TokenKind::Star)) {
            advance();
            if (!at(TokenKind::Ident) || current().text != "arg") {
                error(current(), "E-CONTRACT-SYNTAX", "expected `arg(n)` after `*`");
                return false;
            }
            advance();
            int index = 0;
            if (!parse_arg_index(index)) {
                return false;
            }
            value.kind = ValueKind::DerefArg;
            value.arg = index;
            return true;
        }
        if (at(TokenKind::Integer)) {
            value.kind = ValueKind::Integer;
            value.integer = advance().integer;
            return true;
        }
        if (!at(TokenKind::Ident)) {
            error(current(), "E-CONTRACT-SYNTAX", "expected condition operand");
            return false;
        }
        const std::string text = current().text;
        if (text == "result") {
            advance();
            value.kind = ValueKind::Result;
            return true;
        }
        if (text == "null") {
            advance();
            value.kind = ValueKind::Null;
            return true;
        }
        if (text == "arg") {
            advance();
            int index = 0;
            if (!parse_arg_index(index)) {
                return false;
            }
            value.kind = ValueKind::Arg;
            value.arg = index;
            return true;
        }
        if (text == "true" || text == "false") {
            error(current(), "E-CONTRACT-SYNTAX", "boolean literals need a comparison operand");
            return false;
        }
        value.kind = ValueKind::Constant;
        value.name = advance().text;
        return true;
    }

    bool parse_arg_index(int& index) {
        if (!expect(TokenKind::LParen, "`(` before argument index")) {
            return false;
        }
        if (!at(TokenKind::Integer) || current().integer < 0) {
            error(current(), "E-CONTRACT-SYNTAX", "expected non-negative argument index");
            return false;
        }
        index = static_cast<int>(advance().integer);
        return expect(TokenKind::RParen, "`)` after argument index");
    }

    bool parse_condition(Condition& condition) {
        return parse_or(condition);
    }

    bool parse_or(Condition& condition) {
        Condition first;
        if (!parse_and(first)) {
            return false;
        }
        if (!at(TokenKind::OrOr)) {
            condition = std::move(first);
            return true;
        }
        condition.kind = Condition::Kind::Or;
        condition.children.push_back(std::move(first));
        while (match(TokenKind::OrOr)) {
            Condition next;
            if (!parse_and(next)) {
                return false;
            }
            condition.children.push_back(std::move(next));
        }
        return true;
    }

    bool parse_and(Condition& condition) {
        Condition first;
        if (!parse_unary(first)) {
            return false;
        }
        if (!at(TokenKind::AndAnd)) {
            condition = std::move(first);
            return true;
        }
        condition.kind = Condition::Kind::And;
        condition.children.push_back(std::move(first));
        while (match(TokenKind::AndAnd)) {
            Condition next;
            if (!parse_unary(next)) {
                return false;
            }
            condition.children.push_back(std::move(next));
        }
        return true;
    }

    bool parse_unary(Condition& condition) {
        if (match(TokenKind::Bang)) {
            condition.kind = Condition::Kind::Not;
            condition.children.resize(1);
            return parse_unary(condition.children.front());
        }
        if (match(TokenKind::LParen)) {
            if (!parse_condition(condition)) {
                return false;
            }
            return expect(TokenKind::RParen, "`)` after condition");
        }
        Condition comparison;
        if (!parse_value(comparison.left)) {
            return false;
        }
        const auto op = comparison_operator();
        if (!op) {
            error(current(), "E-CONTRACT-SYNTAX", "expected comparison operator");
            return false;
        }
        comparison.kind = Condition::Kind::Compare;
        comparison.op = *op;
        advance();
        if (!parse_value(comparison.right)) {
            return false;
        }
        condition = std::move(comparison);
        return true;
    }

    std::optional<CompareOp> comparison_operator() const {
        switch (current().kind) {
        case TokenKind::EqEq:
            return CompareOp::Eq;
        case TokenKind::NotEq:
            return CompareOp::Ne;
        case TokenKind::Lt:
            return CompareOp::Lt;
        case TokenKind::Le:
            return CompareOp::Le;
        case TokenKind::Gt:
            return CompareOp::Gt;
        case TokenKind::Ge:
            return CompareOp::Ge;
        default:
            return std::nullopt;
        }
    }

    bool parse_place(Place& place) {
        if (at(TokenKind::Star)) {
            advance();
            if (!at(TokenKind::Ident) || current().text != "arg") {
                error(current(), "E-CONTRACT-SYNTAX", "expected `arg(n)` after `*`");
                return false;
            }
            advance();
            int index = 0;
            if (!parse_arg_index(index)) {
                return false;
            }
            place.kind = PlaceKind::DerefArg;
            place.index = index;
            return true;
        }
        if (!at(TokenKind::Ident)) {
            error(current(), "E-CONTRACT-SYNTAX", "expected effect place");
            return false;
        }
        if (current().text == "result") {
            advance();
            place.kind = PlaceKind::Result;
            return true;
        }
        if (current().text == "arg") {
            advance();
            int index = 0;
            if (!parse_arg_index(index)) {
                return false;
            }
            place.kind = PlaceKind::Arg;
            place.index = index;
            return true;
        }
        error(current(), "E-CONTRACT-SYNTAX", "expected `result`, `arg(n)` or `*arg(n)`");
        return false;
    }

    bool parse_effect(EffectKind& effect, Place& place) {
        if (!at(TokenKind::Ident)) {
            error(current(), "E-CONTRACT-SYNTAX", "expected effect name");
            return false;
        }
        const Token name = advance();
        const auto parsed = parse_effect_kind(name.text);
        if (!parsed) {
            error(name, "E-CONTRACT-UNKNOWN-EFFECT", std::format("unknown effect `{}`", name.text));
            return false;
        }
        effect = *parsed;
        if (!expect(TokenKind::LParen, "`(` after effect name")) {
            return false;
        }
        if (!parse_place(place)) {
            return false;
        }
        return expect(TokenKind::RParen, "`)` after effect place");
    }

    std::string_view file_;
    std::vector<Token> tokens_;
    std::vector<Diagnostic>& diagnostics_;
    std::size_t index_ = 0;
    bool failed_ = false;
};

}

std::vector<Contract> parse_contract_file(
    std::string_view path,
    std::string_view text,
    std::vector<Diagnostic>& diagnostics
) {
    const std::size_t before = diagnostics.size();
    Lexer lexer(path, text, diagnostics);
    std::vector<Token> tokens = lexer.run();
    if (diagnostics.size() != before) {
        return {};
    }
    return Parser(path, std::move(tokens), diagnostics).run();
}

}
