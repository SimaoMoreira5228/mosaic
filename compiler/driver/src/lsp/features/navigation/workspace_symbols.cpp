#include "lsp/features/navigation/workspace_symbols.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "ast/ast.hpp"
#include "ast/item.hpp"
#include "lsp/features/navigation/document_symbols.hpp"
#include "lsp/protocol/params.hpp"
#include "lsp/protocol/position.hpp"
#include "lsp/protocol/uri.hpp"
#include "lsp/server.hpp"
#include "package/package.hpp"
#include "source_map.hpp"
#include "span.hpp"

namespace mosaic::lsp {

namespace {

struct WorkspaceSymbol {
    std::string name;
    OutlineKind kind = OutlineKind::Function;
    std::string uri;
    Range range;
};

bool same_range(const Range& lhs, const Range& rhs) {
    return lhs.start.line == rhs.start.line && lhs.start.character == rhs.start.character &&
        lhs.end.line == rhs.end.line && lhs.end.character == rhs.end.character;
}

void add_symbol(
    std::vector<WorkspaceSymbol>& out,
    const driver::Compilation&,
    const base::SourceFile& file,
    const std::string& uri,
    std::string name,
    OutlineKind kind,
    base::Span span
) {
    if (span.empty()) {
        return;
    }

    const Range range = range_of(file, span);
    for (const WorkspaceSymbol& existing : out) {
        if (existing.name == name && existing.uri == uri && same_range(existing.range, range)) {
            return;
        }
    }

    out.push_back(
        WorkspaceSymbol{
            .name = std::move(name),
            .kind = kind,
            .uri = uri,
            .range = range,
        }
    );
}

void add_function(
    std::vector<WorkspaceSymbol>& out,
    const driver::Compilation& compilation,
    const base::SourceFile& file,
    const std::string& uri,
    const front::Item& item,
    const front::FnItem& fn
) {
    add_symbol(
        out,
        compilation,
        file,
        uri,
        std::string(compilation.interner.resolve(fn.name)),
        fn.receiver == front::Receiver::None ? OutlineKind::Function : OutlineKind::Method,
        item.span
    );
}

void add_methods(
    std::vector<WorkspaceSymbol>& out,
    const driver::Compilation& compilation,
    const front::Ast& ast,
    const base::SourceFile& file,
    const std::string& uri,
    front::List<front::ItemId> methods
) {
    for (const front::ItemId id : ast.item_lists[methods]) {
        if (id.value >= ast.items.size()) {
            continue;
        }
        const front::Item& item = ast.items[id];
        const auto* fn = std::get_if<front::FnItem>(&item.data);
        if (fn != nullptr) {
            add_function(out, compilation, file, uri, item, *fn);
        }
    }
}

void add_fields(
    std::vector<WorkspaceSymbol>& out,
    const driver::Compilation& compilation,
    const front::Ast& ast,
    const base::SourceFile& file,
    const std::string& uri,
    front::List<front::Field> fields
) {
    for (const front::Field& field : ast.fields[fields]) {
        add_symbol(
            out,
            compilation,
            file,
            uri,
            std::string(compilation.interner.resolve(field.name)),
            OutlineKind::Field,
            field.span
        );
    }
}

void add_item(
    std::vector<WorkspaceSymbol>& out,
    const driver::Compilation& compilation,
    const front::Ast& ast,
    const base::SourceFile& file,
    const std::string& uri,
    const front::Item& item
) {
    if (const auto* fn = std::get_if<front::FnItem>(&item.data)) {
        add_function(out, compilation, file, uri, item, *fn);
        return;
    }

    if (const auto* structure = std::get_if<front::StructItem>(&item.data)) {
        add_symbol(
            out,
            compilation,
            file,
            uri,
            std::string(compilation.interner.resolve(structure->name)),
            OutlineKind::Struct,
            item.span
        );
        add_fields(out, compilation, ast, file, uri, structure->fields);
        add_methods(out, compilation, ast, file, uri, structure->methods);
        return;
    }

    if (const auto* enumeration = std::get_if<front::EnumItem>(&item.data)) {
        add_symbol(
            out,
            compilation,
            file,
            uri,
            std::string(compilation.interner.resolve(enumeration->name)),
            OutlineKind::Enum,
            item.span
        );
        for (const front::Variant& variant : ast.variants[enumeration->variants]) {
            add_symbol(
                out,
                compilation,
                file,
                uri,
                std::string(compilation.interner.resolve(variant.name)),
                OutlineKind::Variant,
                variant.span
            );
            add_fields(out, compilation, ast, file, uri, variant.fields);
        }
        return;
    }

    if (const auto* constant = std::get_if<front::ConstItem>(&item.data)) {
        add_symbol(
            out,
            compilation,
            file,
            uri,
            std::string(compilation.interner.resolve(constant->name)),
            OutlineKind::Constant,
            item.span
        );
        return;
    }

    if (const auto* alias = std::get_if<front::TypeAliasItem>(&item.data)) {
        add_symbol(
            out,
            compilation,
            file,
            uri,
            std::string(compilation.interner.resolve(alias->name)),
            OutlineKind::TypeAlias,
            item.span
        );
        return;
    }

    if (const auto* interface_decl = std::get_if<front::InterfaceItem>(&item.data)) {
        add_symbol(
            out,
            compilation,
            file,
            uri,
            std::string(compilation.interner.resolve(interface_decl->name)),
            OutlineKind::Interface,
            item.span
        );
        add_methods(out, compilation, ast, file, uri, interface_decl->methods);
        return;
    }

    if (const auto* test = std::get_if<front::TestItem>(&item.data)) {
        add_symbol(
            out,
            compilation,
            file,
            uri,
            std::string(compilation.interner.resolve(test->name)),
            OutlineKind::Test,
            item.span
        );
        return;
    }

    if (const auto* extension = std::get_if<front::ExtendItem>(&item.data)) {
        for (const front::ItemId id : ast.item_lists[extension->methods]) {
            if (id.value >= ast.items.size()) {
                continue;
            }
            const front::Item& method = ast.items[id];
            const auto* fn = std::get_if<front::FnItem>(&method.data);
            if (fn != nullptr) {
                add_function(out, compilation, file, uri, method, *fn);
            }
        }
    }
}

bool matches(std::string_view name, std::string_view query) {
    if (query.empty()) {
        return false;
    }

    for (std::size_t start = 0; start + query.size() <= name.size(); ++start) {
        std::size_t index = 0;
        while (index < query.size()) {
            const char left = name[start + index];
            const char right = query[index];
            const char folded_left =
                left >= 'A' && left <= 'Z' ? static_cast<char>(left - 'A' + 'a') : left;
            const char folded_right =
                right >= 'A' && right <= 'Z' ? static_cast<char>(right - 'A' + 'a') : right;
            if (folded_left != folded_right) {
                break;
            }
            ++index;
        }
        if (index == query.size()) {
            return true;
        }
    }
    return false;
}

std::vector<WorkspaceSymbol>
collect_symbols(const driver::Compilation& compilation, std::string_view query) {
    std::vector<WorkspaceSymbol> symbols;
    const sema::Package& package = compilation.resolved.package;

    for (const sema::Unit& unit : package.units) {
        if (unit.ast == nullptr) {
            continue;
        }
        const base::SourceFile& file = compilation.sources.file(unit.file);
        const std::string uri = path_to_uri(file.path());

        for (const front::ItemId id : unit.ast->item_lists[unit.ast->module.items]) {
            if (id.value >= unit.ast->items.size()) {
                continue;
            }
            add_item(symbols, compilation, *unit.ast, file, uri, unit.ast->items[id]);
        }
    }

    std::vector<WorkspaceSymbol> filtered;
    filtered.reserve(symbols.size());
    for (WorkspaceSymbol& symbol : symbols) {
        if (matches(symbol.name, query)) {
            filtered.push_back(std::move(symbol));
        }
    }
    return filtered;
}

}

Json workspace_symbols_result(const driver::Compilation& compilation, std::string_view query) {
    Json result = Json::array();
    for (const WorkspaceSymbol& symbol : collect_symbols(compilation, query)) {
        Json location = Json::object();
        location.set("uri", Json::string(symbol.uri));
        location.set("range", range_json(symbol.range));

        Json item = Json::object();
        item.set("name", Json::string(symbol.name));
        item.set("kind", Json::integer(symbol_kind(symbol.kind)));
        item.set("location", std::move(location));
        result.push(std::move(item));
    }
    return result;
}

void Server::workspace_symbol_request(const Json& id, const Json* params) {
    const std::string query = string_field(params, "query");
    if (query.empty() || documents_.empty()) {
        respond(id, Json::array());
        return;
    }

    const auto first = documents_.begin();
    const std::vector<Document> documents = gather_documents(project_key(first->second));
    AnalysisSnapshot snapshot = analyze_snapshot(documents);
    if (!snapshot.error.empty()) {
        respond(id, Json::array());
        return;
    }

    respond(id, workspace_symbols_result(snapshot.compilation, query));
}

}
