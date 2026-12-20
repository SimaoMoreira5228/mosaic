#include "lsp/analysis/semantic.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "def/def.hpp"
#include "lsp/protocol/uri.hpp"
#include "package/package.hpp"

namespace mosaic::lsp {

std::string canonical_path(std::string_view path) {
    std::error_code error;
    const std::filesystem::path canonical =
        std::filesystem::weakly_canonical(std::filesystem::path(std::string(path)), error);
    return error ? std::string(path) : canonical.string();
}

std::optional<UnitContext>
find_unit(const driver::Compilation& compilation, std::string_view document_uri) {
    const std::string key = canonical_path(uri_to_path(document_uri));
    const sema::Package& package = compilation.resolved.package;

    for (std::uint32_t unit = 0; unit < package.units.size(); ++unit) {
        const base::FileId file = package.units[unit].file;
        if (canonical_path(compilation.sources.file(file).path()) != key) {
            continue;
        }
        if (unit >= compilation.resolved.units.size() || unit >= compilation.typed.units.size()) {
            return std::nullopt;
        }

        return UnitContext{
            .unit = unit,
            .ast = package.units[unit].ast,
            .resolution = &compilation.resolved.units[unit],
            .types = &compilation.typed.units[unit],
            .file = file,
        };
    }
    return std::nullopt;
}

std::optional<front::ItemId> find_item(const front::Ast& ast, std::uint32_t offset) {
    std::optional<front::ItemId> best;
    std::optional<base::Span> best_span;

    for (std::size_t i = 0; i < ast.items.size(); ++i) {
        const auto id = front::ItemId{static_cast<std::uint32_t>(i)};
        const base::Span span = ast.items[id].span;
        if (span.empty() || offset < span.start || offset >= span.end) {
            continue;
        }
        if (!best_span || span.length() < best_span->length()) {
            best = id;
            best_span = span;
        }
    }
    return best;
}

std::optional<std::uint32_t>
local_index(const UnitContext& context, base::Span span, const sema::Resolution& resolution) {
    if (resolution.kind != sema::ResKind::Local) {
        return std::nullopt;
    }

    const std::optional<front::ItemId> owner = find_item(*context.ast, span.start);
    if (!owner || owner->value >= context.resolution->bodies.size()) {
        return std::nullopt;
    }

    const sema::LocalRange range = context.resolution->bodies[owner->value];
    if (resolution.id >= range.count) {
        return std::nullopt;
    }
    return range.start + resolution.id;
}

std::string show_type(const driver::Compilation& compilation, sema::TypeRef type) {
    return sema::type_name(
        compilation.typed,
        compilation.resolved.package,
        compilation.interner,
        type
    );
}

std::string signature(const driver::Compilation& compilation, sema::DefId def_id) {
    const sema::Package& package = compilation.resolved.package;
    if (!def_id.valid() || def_id.value >= package.defs.size()) {
        return "fn";
    }

    const sema::Def& def = package.defs[def_id];
    const std::string name(compilation.interner.resolve(def.name));
    if (def.unit >= package.units.size() || !def.item.valid() ||
        def.unit >= compilation.typed.units.size()) {
        return std::string("fn ") + name;
    }

    const front::Item& item = package.ast(def.unit).items[def.item];
    const auto* fn = std::get_if<front::FnItem>(&item.data);
    if (fn == nullptr) {
        return std::string("fn ") + name;
    }

    const sema::UnitTypes& types = compilation.typed.units[def.unit];
    std::string text = "fn ";
    text += name;
    text += '(';

    bool first = true;
    if (fn->receiver != front::Receiver::None) {
        first = false;
        switch (fn->receiver) {
        case front::Receiver::None:
            break;
        case front::Receiver::Value:
            text += "self";
            break;
        case front::Receiver::Ref:
            text += "&self";
            break;
        case front::Receiver::RefMut:
            text += "&mut self";
            break;
        }
    }

    for (const front::Param& param : package.ast(def.unit).params[fn->params]) {
        if (!first) {
            text += ", ";
        }
        first = false;
        text += compilation.interner.resolve(param.name);
        text += ": ";
        text += show_type(compilation, types.of(param.type));
    }

    text += ')';
    if (fn->ret.valid()) {
        text += " -> ";
        text += show_type(compilation, types.of(fn->ret));
    }
    return text;
}

std::string describe_def(const driver::Compilation& compilation, sema::DefId def_id) {
    const sema::Package& package = compilation.resolved.package;
    if (!def_id.valid() || def_id.value >= package.defs.size()) {
        return {};
    }

    const sema::Def& def = package.defs[def_id];
    if (def.kind == sema::DefKind::Fn || def.kind == sema::DefKind::Method) {
        return signature(compilation, def_id);
    }

    std::string text(sema::def_kind_name(def.kind));
    text += ' ';
    text += compilation.interner.resolve(def.name);
    return text;
}

std::optional<SymbolSafety>
symbol_safety(const driver::Compilation& compilation, sema::DefId def_id) {
    const sema::Package& package = compilation.resolved.package;
    if (!def_id.valid() || def_id.value >= package.defs.size()) {
        return std::nullopt;
    }

    const sema::Def& def = package.defs[def_id];
    if (def.unit >= package.units.size() || def.unit >= package.unit_modules.size()) {
        return std::nullopt;
    }

    const sema::ModuleId module = package.unit_modules[def.unit];
    const std::string_view path = compilation.interner.resolve(package.modules[module].path);
    const sema::FnSig* sig = compilation.typed.sigs.fn(def_id);
    const bool imported_c = path.starts_with("c.h") || (sig != nullptr && sig->is_extern_c);

    SymbolSafety safety;
    safety.imported_c = imported_c;
    safety.is_unsafe = sig != nullptr ? sig->is_unsafe : imported_c;
    if (imported_c) {
        safety.trust = "raw C";
    }
    return safety;
}

std::string doc_comment(const driver::Compilation& compilation, sema::DefId def_id) {
    const sema::Package& package = compilation.resolved.package;
    if (!def_id.valid() || def_id.value >= package.defs.size()) {
        return {};
    }

    const sema::Def& def = package.defs[def_id];
    if (def.unit >= package.units.size() || def.span.empty()) {
        return {};
    }

    const base::SourceFile& file = compilation.sources.file(package.units[def.unit].file);
    const std::string_view text = file.text();
    if (def.span.start > text.size()) {
        return {};
    }

    std::vector<std::string> lines;
    const std::size_t previous_newline =
        text.rfind('\n', def.span.start == 0 ? 0 : def.span.start - 1);
    std::size_t line_start =
        previous_newline == std::string_view::npos || previous_newline >= def.span.start
        ? 0
        : previous_newline + 1;
    while (line_start > 0) {
        const std::size_t previous_end = line_start - 1;
        const std::size_t before =
            previous_end == 0 ? std::string_view::npos : text.rfind('\n', previous_end - 1);
        const std::size_t begin = before == std::string_view::npos ? 0 : before + 1;
        std::string_view line = text.substr(begin, previous_end - begin);
        while (!line.empty() &&
               (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.remove_suffix(1);
        }
        std::size_t first = 0;
        while (first < line.size() && (line[first] == ' ' || line[first] == '\t')) {
            ++first;
        }
        line.remove_prefix(first);
        if (!line.starts_with("///")) {
            break;
        }
        line.remove_prefix(3);
        if (!line.empty() && line.front() == ' ') {
            line.remove_prefix(1);
        }
        lines.emplace_back(line);
        if (begin == 0) {
            break;
        }
        line_start = begin;
    }

    std::string result;
    for (auto it = lines.rbegin(); it != lines.rend(); ++it) {
        if (!result.empty()) {
            result += '\n';
        }
        result += *it;
    }
    return result;
}

sema::TypeRef peel_references(const sema::TypeTable& types, sema::TypeRef type) {
    for (std::size_t step = 0; step < 8 && type.valid() && sema::is_reference(types.kind(type));
         ++step) {
        type = types.inner(type);
    }
    return type;
}

}
