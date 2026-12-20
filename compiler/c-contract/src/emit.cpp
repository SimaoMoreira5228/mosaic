#include "contract.hpp"

#include <string>

namespace mosaic::c_contract {

namespace {

std::string quote(std::string_view value) {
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

std::string emit_fact(const ArgFact& fact) {
    std::string out = role_name(fact.role);
    if (!fact.params.empty()) {
        out += '(';
        for (std::size_t index = 0; index < fact.params.size(); ++index) {
            if (index != 0) {
                out += ", ";
            }
            out += fact.params[index];
        }
        out += ')';
    }
    return out;
}

std::string emit_condition(const Condition& condition) {
    return condition.canonical();
}

void emit_clauses(std::string& out, const std::vector<Clause>& clauses, std::string_view keyword) {
    for (const Clause& clause : clauses) {
        out += "    ";
        out += keyword;
        out += '(';
        out += emit_condition(clause.condition);
        out += "): ";
        out += effect_kind_name(clause.effect);
        out += '(';
        out += clause.place.canonical();
        out += ");\n";
    }
}

}

std::string emit_contract(const Contract& contract) {
    std::string out;
    out += "contract ";
    out += contract.name;
    out += " {\n";
    if (!contract.source.empty()) {
        out += "    source ";
        out += quote(contract.source);
        out += ";\n";
    }
    if (!contract.version.empty()) {
        out += "    version ";
        out += quote(contract.version);
        out += ";\n";
    }
    if (!contract.target.empty()) {
        out += "    target ";
        out += quote(contract.target);
        out += ";\n";
    }
    out += "    provenance ";
    out += provenance_name(contract.provenance);
    out += ";\n";
    if (!contract.reviewed_by.empty()) {
        out += "    reviewed_by ";
        out += quote(contract.reviewed_by);
        out += ";\n";
    }
    if (!contract.evidence.empty()) {
        out += "    evidence ";
        out += quote(contract.evidence);
        out += ";\n";
    }
    if (!contract.constants.empty()) {
        out += '\n';
        for (const Constant& constant : contract.constants) {
            out += "    constant ";
            out += constant.name;
            out += " = ";
            out += std::to_string(constant.value);
            out += ";\n";
        }
    }
    for (const FunctionContract& function : contract.functions) {
        out += "\n    fn ";
        out += function.name;
        out += " {\n";
        for (std::size_t index = 0; index < function.args.size(); ++index) {
            out += "        arg(";
            out += std::to_string(index);
            out += "): ";
            out += emit_fact(function.args[index]);
            out += ";\n";
        }
        out += "        result: ";
        out += emit_fact(function.result);
        out += ";\n";
        emit_clauses(out, function.preconditions, "requires");
        emit_clauses(out, function.ensures, "ensures");
        out += "    }\n";
    }
    out += "}\n";
    return out;
}

}
