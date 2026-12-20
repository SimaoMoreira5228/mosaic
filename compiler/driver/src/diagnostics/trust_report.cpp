#include "diagnostics/trust_report.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "diagnostics/diagnostics_json.hpp"
#include "run/pipeline.hpp"

namespace mosaic::driver {

namespace {

using FunctionCounts = std::map<std::string, std::size_t>;

struct ModuleTrust {
    std::size_t unsafe_blocks = 0;
    std::map<std::string, FunctionCounts> primitives;
};

struct FunctionSpan {
    base::Span span;
    std::string name;
};

class TrustScanner {
  public:
    TrustScanner(
        const sema::Resolved& resolved,
        const sema::Typed& typed,
        const base::Interner& interner
    ) :
        resolved_(resolved), typed_(typed), interner_(interner),
        modules_(resolved.package.modules.size()), functions_(resolved.package.units.size()) {
    }

    [[nodiscard]] std::vector<ModuleTrust> scan() {
        collect_functions();

        for (std::uint32_t unit = 0; unit < resolved_.package.units.size(); ++unit) {
            scan_unit(unit);
        }

        return std::move(modules_);
    }

  private:
    void collect_functions() {
        const sema::Package& package = resolved_.package;

        for (std::uint32_t i = 0; i < package.defs.size(); ++i) {
            const sema::Def& def = package.defs[sema::DefId{i}];
            const bool is_function =
                def.kind == sema::DefKind::Fn || def.kind == sema::DefKind::Method;
            if (!is_function || !def.item.valid()) {
                continue;
            }

            const front::Ast& ast = package.ast(def.unit);
            functions_[def.unit].push_back(
                FunctionSpan{.span = ast.items[def.item].span, .name = qualified_name(def)}
            );
        }
    }

    [[nodiscard]] std::string qualified_name(const sema::Def& def) const {
        const std::string name(interner_.resolve(def.name));
        if (def.kind != sema::DefKind::Method || !def.parent.valid()) {
            return name;
        }

        sema::DefId owner = def.parent;
        if (resolved_.package.defs[owner].kind == sema::DefKind::Extend) {
            owner = resolved_.package.defs[owner].parent;
        }
        if (!owner.valid()) {
            return name;
        }

        return std::string(interner_.resolve(resolved_.package.defs[owner].name)) + "." + name;
    }

    [[nodiscard]] std::string enclosing_function(std::uint32_t unit, base::Span span) const {
        const FunctionSpan* innermost = nullptr;

        for (const FunctionSpan& function : functions_[unit]) {
            const bool contains =
                function.span.start <= span.start && span.end <= function.span.end;
            if (!contains) {
                continue;
            }

            if (innermost == nullptr || function.span.length() < innermost->span.length()) {
                innermost = &function;
            }
        }

        return innermost == nullptr ? "<top-level>" : innermost->name;
    }

    void record(std::uint32_t unit, front::ExprId expr, const std::string& primitive) {
        const sema::ModuleId module = resolved_.package.unit_modules[unit];
        const base::Span span = resolved_.package.ast(unit).exprs[expr].span;

        ++modules_[module.value].primitives[primitive][enclosing_function(unit, span)];
    }

    void scan_unit(std::uint32_t unit) {
        const front::Ast& ast = resolved_.package.ast(unit);
        const sema::ModuleId module = resolved_.package.unit_modules[unit];

        for (std::uint32_t i = 0; i < ast.exprs.size(); ++i) {
            const front::ExprId id{i};
            const front::ExprData& data = ast.exprs[id].data;

            if (const auto* block = std::get_if<front::BlockExpr>(&data)) {
                modules_[module.value].unsafe_blocks += block->is_unsafe ? 1 : 0;
            } else if (const auto* unary = std::get_if<front::UnaryExpr>(&data)) {
                scan_unary(unit, id, *unary);
            } else if (const auto* call = std::get_if<front::CallExpr>(&data)) {
                scan_callee(unit, id, resolved_.units[unit].of(call->callee));
            } else if (std::holds_alternative<front::MethodCallExpr>(data)) {
                scan_callee(unit, id, resolved_.units[unit].of(id));
            }
        }
    }

    void scan_unary(std::uint32_t unit, front::ExprId id, const front::UnaryExpr& unary) {
        if (unary.op != front::UnaryOp::Deref) {
            return;
        }

        const sema::TypeRef operand = typed_.units[unit].of(unary.operand);
        if (typed_.types.kind(operand) == sema::TypeKind::Raw) {
            record(unit, id, "raw-deref");
        }
    }

    void scan_callee(std::uint32_t unit, front::ExprId call, const sema::Resolution& callee) {
        const bool is_def =
            callee.kind == sema::ResKind::Item || callee.kind == sema::ResKind::Builtin;
        if (!is_def) {
            return;
        }

        const sema::DefId def{callee.id};
        const std::string name(interner_.resolve(resolved_.package.defs[def].name));

        if (callee.kind == sema::ResKind::Builtin && name.starts_with("ptr_")) {
            record(unit, call, name);
            return;
        }

        if (callee.kind == sema::ResKind::Builtin &&
            (name.starts_with("thread_") || name.starts_with("channel_"))) {
            record(unit, call, name);
            return;
        }

        if (is_c_function(def)) {
            record(unit, call, "c-call:" + name);
        }
    }

    [[nodiscard]] bool is_c_function(sema::DefId def) const {
        const sema::FnSig* sig = typed_.sigs.fn(def);
        if (sig == nullptr || sig->has_body) {
            return false;
        }
        if (sig->is_extern_c) {
            return true;
        }

        const sema::ModuleId module =
            resolved_.package.unit_modules[resolved_.package.defs[def].unit];
        return interner_.resolve(resolved_.package.modules[module].path).starts_with("c.h");
    }

    const sema::Resolved& resolved_;
    const sema::Typed& typed_;
    const base::Interner& interner_;
    std::vector<ModuleTrust> modules_;
    std::vector<std::vector<FunctionSpan>> functions_;
};

void print_primitive(
    std::ostream& out,
    const std::string& primitive,
    const FunctionCounts& functions
) {
    std::size_t total = 0;
    for (const auto& [name, count] : functions) {
        total += count;
    }

    out << "  " << primitive << " count=" << total << " in";

    const char* separator = " ";
    for (const auto& [name, count] : functions) {
        out << separator << name << " x" << count;
        separator = ", ";
    }

    out << '\n';
}

}

std::string quoted(std::string_view text) {
    std::string out = "\"";
    for (const char character : text) {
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

bool matches_source(std::string_view source, const CImportUse& use) {
    if (source.empty()) {
        return false;
    }
    if (use.header == source || use.resolved == source) {
        return true;
    }
    const std::filesystem::path source_path(source);
    const std::filesystem::path resolved(use.resolved);
    if (source_path.filename() == use.header || source_path.filename() == resolved.filename()) {
        return true;
    }
    return use.resolved.ends_with(source);
}

void print_contracts(const Compilation& compilation, std::ostream& out) {
    if (compilation.contracts.contracts.empty()) {
        return;
    }
    out << "contracts:\n";
    for (const c_contract::LoadedContract& loaded : compilation.contracts.contracts) {
        const c_contract::Contract& contract = loaded.contract;
        const bool reviewed = contract.provenance == c_contract::Provenance::Reviewed;
        out << "contract " << contract.name << " ["
            << c_contract::provenance_name(contract.provenance)
            << "] contracted-safe=" << (reviewed ? "yes" : "no") << " hash=" << loaded.hash
            << " functions=" << contract.functions.size() << " source=" << quoted(contract.source)
            << " version=" << quoted(contract.version) << " target=" << quoted(contract.target)
            << " path=" << loaded.path << '\n';
        for (const c_contract::FunctionContract& function : contract.functions) {
            out << "  fn " << function.name << " args=" << function.args.size()
                << " requires=" << function.preconditions.size()
                << " ensures=" << function.ensures.size() << '\n';
        }
        bool used = false;
        for (const CImportUse& use : compilation.set.c_imports) {
            if (!matches_source(contract.source, use)) {
                continue;
            }
            used = true;
            out << "  use module " << use.module << " header=" << use.header
                << " site=" << use.resolved << '\n';
        }
        if (!used) {
            out << "  use module <unbound> site=" << loaded.path << '\n';
        }
    }
}

void report_trust(const Compilation& compilation, std::ostream& out) {
    const sema::Resolved& resolved = compilation.resolved;
    const sema::Typed& typed = compilation.typed;
    const base::Interner& interner = compilation.interner;
    const sema::Package& package = resolved.package;
    const std::vector<ModuleTrust> trust = TrustScanner(resolved, typed, interner).scan();

    std::vector<sema::ModuleId> order;
    order.reserve(package.modules.size());
    for (std::uint32_t i = 0; i < package.modules.size(); ++i) {
        order.push_back(sema::ModuleId{i});
    }

    std::ranges::sort(order, [&](sema::ModuleId lhs, sema::ModuleId rhs) {
        return interner.resolve(package.modules[lhs].path) <
            interner.resolve(package.modules[rhs].path);
    });

    for (const sema::ModuleId id : order) {
        const sema::ModuleInfo& module = package.modules[id];
        const ModuleTrust& entry = trust[id.value];

        out << "module " << interner.resolve(module.path) << ' '
            << (module.permissive ? "[permissive]" : "[strict]")
            << " unsafe-blocks=" << entry.unsafe_blocks << '\n';

        for (const auto& [primitive, functions] : entry.primitives) {
            print_primitive(out, primitive, functions);
        }
    }

    print_contracts(compilation, out);
}

void report_trust_json(const Compilation& compilation, std::ostream& out) {
    const sema::Resolved& resolved = compilation.resolved;
    const sema::Typed& typed = compilation.typed;
    const base::Interner& interner = compilation.interner;
    const sema::Package& package = resolved.package;
    const std::vector<ModuleTrust> trust = TrustScanner(resolved, typed, interner).scan();

    std::vector<sema::ModuleId> order;
    order.reserve(package.modules.size());
    for (std::uint32_t i = 0; i < package.modules.size(); ++i) {
        order.push_back(sema::ModuleId{i});
    }
    std::ranges::sort(order, [&](sema::ModuleId lhs, sema::ModuleId rhs) {
        return interner.resolve(package.modules[lhs].path) <
            interner.resolve(package.modules[rhs].path);
    });

    std::string out_text = "{\"modules\":[";
    for (std::size_t index = 0; index < order.size(); ++index) {
        if (index != 0) {
            out_text += ',';
        }
        const sema::ModuleId id = order[index];
        const sema::ModuleInfo& module = package.modules[id];
        const ModuleTrust& entry = trust[id.value];

        out_text += "{\"path\":";
        append_json_string(out_text, interner.resolve(module.path));
        out_text += ",\"trust\":";
        append_json_string(out_text, module.permissive ? "permissive" : "strict");
        out_text += ",\"unsafe_blocks\":" + std::to_string(entry.unsafe_blocks);
        out_text += ",\"primitives\":[";
        bool first_primitive = true;
        for (const auto& [primitive, functions] : entry.primitives) {
            if (!first_primitive) {
                out_text += ',';
            }
            first_primitive = false;
            std::size_t total = 0;
            for (const auto& [name, count] : functions) {
                static_cast<void>(name);
                total += count;
            }
            out_text += "{\"name\":";
            append_json_string(out_text, primitive);
            out_text += ",\"count\":" + std::to_string(total) + ",\"functions\":[";
            bool first_function = true;
            for (const auto& [name, count] : functions) {
                if (!first_function) {
                    out_text += ',';
                }
                first_function = false;
                out_text += "{\"name\":";
                append_json_string(out_text, name);
                out_text += ",\"count\":" + std::to_string(count) + '}';
            }
            out_text += "]}";
        }
        out_text += "]}";
    }
    out_text += "],\"contracts\":[";
    for (std::size_t index = 0; index < compilation.contracts.contracts.size(); ++index) {
        if (index != 0) {
            out_text += ',';
        }
        const c_contract::LoadedContract& loaded = compilation.contracts.contracts[index];
        const c_contract::Contract& contract = loaded.contract;
        const bool reviewed = contract.provenance == c_contract::Provenance::Reviewed;
        out_text += "{\"name\":";
        append_json_string(out_text, contract.name);
        out_text += ",\"provenance\":";
        append_json_string(out_text, c_contract::provenance_name(contract.provenance));
        out_text += ",\"contracted_safe\":";
        out_text += reviewed ? "true" : "false";
        out_text += ",\"hash\":";
        append_json_string(out_text, loaded.hash);
        out_text += ",\"path\":";
        append_json_string(out_text, loaded.path);
        out_text += ",\"source\":";
        append_json_string(out_text, contract.source);
        out_text += ",\"version\":";
        append_json_string(out_text, contract.version);
        out_text += ",\"target\":";
        append_json_string(out_text, contract.target);
        out_text += ",\"functions\":[";
        for (std::size_t function_index = 0; function_index < contract.functions.size();
             ++function_index) {
            if (function_index != 0) {
                out_text += ',';
            }
            out_text += "{\"name\":";
            append_json_string(out_text, contract.functions[function_index].name);
            out_text += "}";
        }
        out_text += "],\"uses\":[";
        bool first_use = true;
        for (const CImportUse& use : compilation.set.c_imports) {
            if (!matches_source(contract.source, use)) {
                continue;
            }
            if (!first_use) {
                out_text += ',';
            }
            first_use = false;
            out_text += "{\"module\":";
            append_json_string(out_text, use.module);
            out_text += ",\"header\":";
            append_json_string(out_text, use.header);
            out_text += ",\"site\":";
            append_json_string(out_text, use.resolved);
            out_text += "}";
        }
        if (first_use) {
            out_text += "{\"module\":\"<unbound>\",\"header\":\"\",\"site\":";
            append_json_string(out_text, loaded.path);
            out_text += "}";
        }
        out_text += "]}";
    }
    out_text += "]}\n";
    out << out_text;
}

}
