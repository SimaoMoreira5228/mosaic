#include "lsp/features/navigation/document_symbols.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "ast/ast.hpp"
#include "ast/item.hpp"
#include "lsp/analysis/semantic.hpp"
#include "lsp/protocol/params.hpp"
#include "lsp/protocol/position.hpp"
#include "lsp/server.hpp"
#include "source_map.hpp"
#include "span.hpp"

namespace mosaic::lsp {

std::int64_t symbol_kind(OutlineKind kind) {
    switch (kind) {
    case OutlineKind::Module:
        return 2;
    case OutlineKind::Struct:
        return 23;
    case OutlineKind::Enum:
        return 10;
    case OutlineKind::Variant:
        return 22;
    case OutlineKind::Field:
        return 8;
    case OutlineKind::Function:
    case OutlineKind::Test:
        return 12;
    case OutlineKind::Method:
        return 6;
    case OutlineKind::Constant:
        return 14;
    case OutlineKind::Interface:
        return 11;
    case OutlineKind::TypeAlias:
        return 26;
    }
    return 13;
}

namespace {

bool is_identifier(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

bool is_blank(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

std::string module_name(
    const driver::Compilation& compilation,
    const front::Ast& ast,
    const base::SourceFile& file
) {
    if (ast.module.has_declaration) {
        std::string name;
        for (const base::Symbol segment : ast.symbol_lists[ast.module.path]) {
            if (!name.empty()) {
                name += '.';
            }
            name += compilation.interner.resolve(segment);
        }
        return name;
    }

    const std::string_view path = file.path();
    const std::size_t slash = path.find_last_of("/\\");
    const std::size_t dot = path.find_last_of('.');
    const std::size_t begin = slash == std::string_view::npos ? 0 : slash + 1;
    const std::size_t end = dot == std::string_view::npos || dot < begin ? path.size() : dot;
    return std::string(path.substr(begin, end - begin));
}

base::Span module_selection(const front::Ast& ast, const base::SourceFile& file) {
    if (!ast.module.has_declaration || ast.module.path.count == 0) {
        return ast.module.span;
    }

    const std::string_view text = file.text();
    std::size_t search = ast.module.span.start;
    while (search < text.size()) {
        const std::size_t found = text.find("module", search);
        if (found == std::string_view::npos || found >= ast.module.span.end) {
            break;
        }

        const bool left_ok = found == 0 || !is_identifier(text[found - 1]);
        std::size_t cursor = found + 6;
        while (cursor < text.size() && is_blank(text[cursor])) {
            ++cursor;
        }
        if (left_ok && cursor < text.size() && is_identifier(text[cursor])) {
            const std::size_t begin = cursor;
            while (cursor < text.size() && (is_identifier(text[cursor]) || text[cursor] == '.')) {
                ++cursor;
            }
            return base::Span{
                .start = static_cast<std::uint32_t>(begin),
                .end = static_cast<std::uint32_t>(cursor),
            };
        }
        search = found + 6;
    }
    return ast.module.span;
}

Json symbol_json(
    std::string name,
    OutlineKind kind,
    const base::SourceFile& file,
    base::Span span,
    base::Span selection,
    Json children
) {
    Json json = Json::object();
    json.set("name", Json::string(std::move(name)));
    json.set("kind", Json::integer(symbol_kind(kind)));
    json.set("range", range_json(range_of(file, span)));
    json.set("selectionRange", range_json(range_of(file, selection)));
    if (children.is_array() && !children.elements().empty()) {
        json.set("children", std::move(children));
    }
    return json;
}

Json field_symbols(
    const driver::Compilation& compilation,
    const front::Ast& ast,
    const base::SourceFile& file,
    front::List<front::Field> fields
) {
    Json children = Json::array();
    for (const front::Field& field : ast.fields[fields]) {
        children.push(symbol_json(
            std::string(compilation.interner.resolve(field.name)),
            OutlineKind::Field,
            file,
            field.span,
            field.name_span,
            Json::array()
        ));
    }
    return children;
}

Json method_symbols(
    const driver::Compilation& compilation,
    const front::Ast& ast,
    const base::SourceFile& file,
    front::List<front::ItemId> methods
) {
    Json children = Json::array();
    for (const front::ItemId id : ast.item_lists[methods]) {
        if (id.value >= ast.items.size()) {
            continue;
        }
        const front::Item& item = ast.items[id];
        const auto* fn = std::get_if<front::FnItem>(&item.data);
        if (fn == nullptr) {
            continue;
        }
        children.push(symbol_json(
            std::string(compilation.interner.resolve(fn->name)),
            OutlineKind::Method,
            file,
            item.span,
            fn->name_span,
            Json::array()
        ));
    }
    return children;
}

Json item_symbol(
    const driver::Compilation& compilation,
    const front::Ast& ast,
    const base::SourceFile& file,
    const front::Item& item
) {
    if (const auto* fn = std::get_if<front::FnItem>(&item.data)) {
        return symbol_json(
            std::string(compilation.interner.resolve(fn->name)),
            fn->receiver == front::Receiver::None ? OutlineKind::Function : OutlineKind::Method,
            file,
            item.span,
            fn->name_span,
            Json::array()
        );
    }

    if (const auto* structure = std::get_if<front::StructItem>(&item.data)) {
        Json children = Json::array();
        const Json fields = field_symbols(compilation, ast, file, structure->fields);
        for (const Json& field : fields.elements()) {
            children.push(field);
        }
        const Json methods = method_symbols(compilation, ast, file, structure->methods);
        for (const Json& method : methods.elements()) {
            children.push(method);
        }
        return symbol_json(
            std::string(compilation.interner.resolve(structure->name)),
            OutlineKind::Struct,
            file,
            item.span,
            structure->name_span,
            std::move(children)
        );
    }

    if (const auto* enumeration = std::get_if<front::EnumItem>(&item.data)) {
        Json children = Json::array();
        for (const front::Variant& variant : ast.variants[enumeration->variants]) {
            Json variant_children = field_symbols(compilation, ast, file, variant.fields);
            children.push(symbol_json(
                std::string(compilation.interner.resolve(variant.name)),
                OutlineKind::Variant,
                file,
                variant.span,
                variant.name_span,
                std::move(variant_children)
            ));
        }
        return symbol_json(
            std::string(compilation.interner.resolve(enumeration->name)),
            OutlineKind::Enum,
            file,
            item.span,
            enumeration->name_span,
            std::move(children)
        );
    }

    if (const auto* constant = std::get_if<front::ConstItem>(&item.data)) {
        return symbol_json(
            std::string(compilation.interner.resolve(constant->name)),
            OutlineKind::Constant,
            file,
            item.span,
            constant->name_span,
            Json::array()
        );
    }

    if (const auto* alias = std::get_if<front::TypeAliasItem>(&item.data)) {
        return symbol_json(
            std::string(compilation.interner.resolve(alias->name)),
            OutlineKind::TypeAlias,
            file,
            item.span,
            alias->name_span,
            Json::array()
        );
    }

    if (const auto* interface_decl = std::get_if<front::InterfaceItem>(&item.data)) {
        return symbol_json(
            std::string(compilation.interner.resolve(interface_decl->name)),
            OutlineKind::Interface,
            file,
            item.span,
            interface_decl->name_span,
            method_symbols(compilation, ast, file, interface_decl->methods)
        );
    }

    if (const auto* test = std::get_if<front::TestItem>(&item.data)) {
        return symbol_json(
            std::string(compilation.interner.resolve(test->name)),
            OutlineKind::Test,
            file,
            item.span,
            test->name_span,
            Json::array()
        );
    }

    return Json::null();
}

Json collect_symbols(const driver::Compilation& compilation, const UnitContext& context) {
    const front::Ast& ast = *context.ast;
    const base::SourceFile& file = compilation.sources.file(context.file);

    Json module = symbol_json(
        module_name(compilation, ast, file),
        OutlineKind::Module,
        file,
        ast.module.span,
        module_selection(ast, file),
        Json::array()
    );

    Json children = Json::array();
    for (const front::ItemId id : ast.item_lists[ast.module.items]) {
        if (id.value >= ast.items.size()) {
            continue;
        }
        const front::Item& item = ast.items[id];
        if (std::holds_alternative<front::ExtendItem>(item.data)) {
            const auto* extension = std::get_if<front::ExtendItem>(&item.data);
            const Json methods = method_symbols(compilation, ast, file, extension->methods);
            for (const Json& method : methods.elements()) {
                children.push(method);
            }
            continue;
        }
        Json symbol = item_symbol(compilation, ast, file, item);
        if (!symbol.is_null()) {
            children.push(std::move(symbol));
        }
    }

    if (!children.elements().empty()) {
        module.set("children", std::move(children));
    }

    Json result = Json::array();
    result.push(std::move(module));
    return result;
}

}

Json document_symbols_result(
    const driver::Compilation& compilation,
    std::string_view document_uri
) {
    const std::optional<UnitContext> context = find_unit(compilation, document_uri);
    if (!context || context->ast == nullptr) {
        return Json::array();
    }
    return collect_symbols(compilation, *context);
}

void Server::document_symbol_request(const Json& id, const Json* params) {
    const std::string uri = string_field(field(params, "textDocument"), "uri");
    if (uri.empty() || !documents_.contains(uri)) {
        respond(id, Json::array());
        return;
    }

    const auto found = documents_.find(uri);
    const std::vector<Document> documents = gather_documents(project_key(found->second));
    AnalysisSnapshot snapshot = analyze_snapshot(documents);
    if (!snapshot.error.empty()) {
        respond(id, Json::array());
        return;
    }

    respond(id, document_symbols_result(snapshot.compilation, uri));
}

}
