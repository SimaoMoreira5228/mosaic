#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "ast/ast.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/package.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "source_map.hpp"

namespace mosaic::sema {

struct Source {
    std::string path;
    std::string text;
};

inline std::vector<std::string> errors(std::initializer_list<std::string_view> codes) {
    return std::vector<std::string>(codes.begin(), codes.end());
}

class Workspace {
  public:
    explicit Workspace(std::vector<Source> files) {
        for (Source& file : files) {
            const auto added = sources.add(std::move(file.path), std::move(file.text));
            asts.push_back(
                front::parse(*added, sources.file(*added).text(), interner, diagnostics)
            );
            ids.push_back(*added);
        }

        parse_errors = diagnostics.error_count();
        for (std::size_t i = 0; i < asts.size(); ++i) {
            units.push_back(Unit{.file = ids[i], .ast = &asts[i]});
        }

        resolved = resolve_package(units, sources, interner, diagnostics);
    }

    explicit Workspace(std::string text) : Workspace(single(std::move(text))) {
    }

    [[nodiscard]] std::vector<std::string> codes() const {
        std::vector<std::string> result;
        for (const base::Diagnostic& diagnostic : diagnostics.all()) {
            if (diagnostic.severity == base::Severity::Error) {
                result.emplace_back(diagnostic.code);
            }
        }
        return result;
    }

    [[nodiscard]] std::vector<std::string> messages() const {
        std::vector<std::string> result;
        for (const base::Diagnostic& diagnostic : diagnostics.all()) {
            if (diagnostic.severity == base::Severity::Error) {
                result.push_back(diagnostic.message);
            }
        }
        return result;
    }

    [[nodiscard]] std::size_t notes() const {
        std::size_t count = 0;
        for (const base::Diagnostic& diagnostic : diagnostics.all()) {
            count += diagnostic.severity == base::Severity::Note ? 1U : 0U;
        }
        return count;
    }

    [[nodiscard]] bool clean() const {
        return parse_errors == 0 && !diagnostics.has_errors();
    }

    [[nodiscard]] const front::Ast& ast(std::size_t unit = 0) const {
        return asts[unit];
    }

    [[nodiscard]] const UnitResolution& unit(std::size_t index = 0) const {
        return resolved.units[index];
    }

    [[nodiscard]] std::string_view text(base::Symbol symbol) const {
        return interner.resolve(symbol);
    }

    [[nodiscard]] front::ExprId
    name_expr(std::string_view name, std::size_t nth = 0, std::size_t unit_index = 0) const {
        std::size_t seen = 0;
        const front::Ast& tree = ast(unit_index);

        for (std::uint32_t i = 0; i < tree.exprs.size(); ++i) {
            const auto* expr = std::get_if<front::NameExpr>(&tree.exprs[front::ExprId{i}].data);
            if (expr != nullptr && text(expr->name) == name && seen++ == nth) {
                return front::ExprId{i};
            }
        }
        return front::ExprId{};
    }

    [[nodiscard]] front::ExprId
    member_expr(std::string_view name, std::size_t nth = 0, std::size_t unit_index = 0) const {
        std::size_t seen = 0;
        const front::Ast& tree = ast(unit_index);

        for (std::uint32_t i = 0; i < tree.exprs.size(); ++i) {
            const front::ExprData& data = tree.exprs[front::ExprId{i}].data;
            const auto* field = std::get_if<front::FieldExpr>(&data);
            const auto* call = std::get_if<front::MethodCallExpr>(&data);

            const bool match = (field != nullptr && text(field->name) == name) ||
                (call != nullptr && text(call->name) == name);
            if (match && seen++ == nth) {
                return front::ExprId{i};
            }
        }
        return front::ExprId{};
    }

    [[nodiscard]] front::TypeId path_type(
        std::string_view first_segment,
        std::size_t nth = 0,
        std::size_t unit_index = 0
    ) const {
        std::size_t seen = 0;
        const front::Ast& tree = ast(unit_index);

        for (std::uint32_t i = 0; i < tree.types.size(); ++i) {
            const auto* type = std::get_if<front::PathType>(&tree.types[front::TypeId{i}].data);
            if (type == nullptr) {
                continue;
            }

            const base::Symbol first = tree.symbol_lists[type->segments][0];
            if (text(first) == first_segment && seen++ == nth) {
                return front::TypeId{i};
            }
        }
        return front::TypeId{};
    }

    [[nodiscard]] front::PatternId
    binding(std::string_view name, std::size_t nth = 0, std::size_t unit_index = 0) const {
        std::size_t seen = 0;
        const front::Ast& tree = ast(unit_index);

        for (std::uint32_t i = 0; i < tree.patterns.size(); ++i) {
            const front::PatternId id{i};
            const auto* pattern = std::get_if<front::BindingPattern>(&tree.patterns[id].data);
            if (pattern != nullptr && text(pattern->name) == name && seen++ == nth) {
                return id;
            }
        }
        return front::PatternId{};
    }

    [[nodiscard]] front::PatternId
    variant_pattern(std::size_t nth = 0, std::size_t unit_index = 0) const {
        std::size_t seen = 0;
        const front::Ast& tree = ast(unit_index);

        for (std::uint32_t i = 0; i < tree.patterns.size(); ++i) {
            const front::PatternId id{i};
            const front::PatternData& data = tree.patterns[id].data;
            const bool is_path = std::holds_alternative<front::VariantPattern>(data) ||
                std::holds_alternative<front::StructPattern>(data) ||
                std::holds_alternative<front::PathPattern>(data);
            if (is_path && seen++ == nth) {
                return id;
            }
        }
        return front::PatternId{};
    }

    [[nodiscard]] std::string show(const Resolution& resolution) const {
        const Package& package = resolved.package;

        switch (resolution.kind) {
        case ResKind::Unresolved:
            return "unresolved";
        case ResKind::Local:
            return "local";
        case ResKind::GenericParam:
            return "generic";
        case ResKind::Field:
            return "field";
        case ResKind::Item: {
            const Def& def = package.defs[DefId{resolution.id}];
            return std::string(def_kind_name(def.kind)) + " " + std::string(text(def.name));
        }
        case ResKind::Builtin:
            return "builtin " + std::string(text(package.defs[DefId{resolution.id}].name));
        case ResKind::Module:
            return "module " + std::string(text(package.modules[ModuleId{resolution.id}].path));
        case ResKind::CNamespace:
            return "c " + std::string(text(package.defs[DefId{resolution.id}].name));
        case ResKind::CMember:
            return "cmember " + std::string(text(base::Symbol{resolution.aux}));
        case ResKind::SelfType:
            return "self";
        }
        return "unresolved";
    }

    [[nodiscard]] std::string
    expr(std::string_view name, std::size_t nth = 0, std::size_t unit_index = 0) const {
        return show(unit(unit_index).of(name_expr(name, nth, unit_index)));
    }

    [[nodiscard]] std::string
    member(std::string_view name, std::size_t nth = 0, std::size_t unit_index = 0) const {
        return show(unit(unit_index).of(member_expr(name, nth, unit_index)));
    }

    [[nodiscard]] std::string
    type(std::string_view name, std::size_t nth = 0, std::size_t unit_index = 0) const {
        return show(unit(unit_index).of(path_type(name, nth, unit_index)));
    }

    [[nodiscard]] std::uint32_t local_offset(
        const Resolution& resolution,
        front::ItemId owner,
        std::size_t unit_index = 0
    ) const {
        return unit(unit_index).locals_of(owner)[resolution.id].span.start;
    }

    [[nodiscard]] front::ItemId top_item(std::size_t nth = 0, std::size_t unit_index = 0) const {
        const front::Ast& tree = ast(unit_index);
        return tree.item_lists[tree.module.items][nth];
    }

    base::SourceMap sources;
    base::Interner interner;
    base::Diagnostics diagnostics;
    std::vector<front::Ast> asts;
    std::vector<base::FileId> ids;
    std::vector<Unit> units;
    std::size_t parse_errors = 0;
    Resolved resolved;

  private:
    static std::vector<Source> single(std::string text) {
        std::vector<Source> files;
        files.push_back(Source{.path = "main.mos", .text = std::move(text)});
        return files;
    }
};

}
