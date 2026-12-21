#include "build/module_interface.hpp"
#include "build/module_summary.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ast/dump/dump.hpp"
#include "lexer/lexer.hpp"
#include "project/package/digest.hpp"

namespace mosaic::driver {

namespace {

std::string hash_text(std::string_view text) {
    return sha256_hex(std::as_bytes(std::span(text)));
}

std::string join_path(
    const front::Ast& ast,
    const base::Interner& interner,
    front::List<base::Symbol> segments
) {
    std::string joined;
    for (const base::Symbol segment : ast.symbol_lists[segments]) {
        if (!joined.empty()) {
            joined += '.';
        }
        joined += interner.resolve(segment);
    }
    return joined;
}

void append_attrs(
    std::string& out,
    const front::Ast& ast,
    const base::Interner& interner,
    front::List<front::Attr> list
) {
    for (const front::Attr& attr : ast.attrs[list]) {
        out += "@";
        out += join_path(ast, interner, attr.path);
        out += "(";
        bool first = true;
        for (const front::ExprId arg : ast.expr_lists[attr.args]) {
            if (!first) {
                out += ",";
            }
            first = false;
            out += front::dump_expr(ast, interner, arg);
        }
        if (attr.has_args && ast.expr_lists[attr.args].empty()) {
            out += ";";
        }
        out += ");";
    }
}

void append_generics(
    std::string& out,
    const front::Ast& ast,
    const base::Interner& interner,
    front::List<front::GenericParam> list
) {
    out += "<";
    bool first = true;
    for (const front::GenericParam& param : ast.generic_params[list]) {
        if (!first) {
            out += ",";
        }
        first = false;
        out += interner.resolve(param.name);
        for (const front::TypeId bound : ast.type_lists[param.bounds]) {
            out += ":";
            out += front::dump_type(ast, interner, bound);
        }
    }
    out += ">";
}

std::string function_header(
    const front::Ast& ast,
    const base::Interner& interner,
    const front::FnItem& fn,
    const front::Item& item
) {
    std::string text;
    text += item.is_pub ? "pub " : "";
    append_attrs(text, ast, interner, item.attrs);
    text += "fn ";
    text += interner.resolve(fn.name);
    append_generics(text, ast, interner, fn.generics);
    text += "(";
    switch (fn.receiver) {
    case front::Receiver::None:
        break;
    case front::Receiver::Value:
        text += "self,";
        break;
    case front::Receiver::Ref:
        text += "&self,";
        break;
    case front::Receiver::RefMut:
        text += "&mut self,";
        break;
    }
    for (const front::Param& param : ast.params[fn.params]) {
        text += interner.resolve(param.name);
        text += ":";
        text += front::dump_type(ast, interner, param.type);
        text += ",";
    }
    text += ")->";
    text += fn.ret.valid() ? front::dump_type(ast, interner, fn.ret) : "()";
    text += fn.is_static ? " static" : "";
    text += fn.is_unsafe ? " unsafe" : "";
    text += fn.is_const ? " const" : "";
    text += fn.is_extern_c ? " externc" : "";
    text += ";";
    return text;
}

struct InterfaceParts {
    std::string interface;
    std::string generic_bodies;
    std::vector<FunctionSummary> functions;
};

void collect_function(
    InterfaceParts& parts,
    const front::Ast& ast,
    const base::Interner& interner,
    const front::FnItem& fn,
    const front::Item& item,
    std::string_view owner
) {
    const std::string header = function_header(ast, interner, fn, item);
    std::string name;
    if (!owner.empty()) {
        name += owner;
        name += ".";
    }
    name += interner.resolve(fn.name);

    const std::string body =
        fn.body.valid() ? front::dump_expr(ast, interner, fn.body) : std::string{};
    const bool generic = fn.generics.count != 0;
    parts.functions.push_back(
        FunctionSummary{
            .name = std::move(name),
            .signature_hash = hash_text(header),
            .body_hash = hash_text(body),
            .generic = generic,
            .has_body = fn.body.valid(),
        }
    );
    if (generic && fn.body.valid()) {
        parts.generic_bodies += header;
        parts.generic_bodies += body;
        parts.generic_bodies += "\n";
    }
}

void collect_methods(
    InterfaceParts& parts,
    const front::Ast& ast,
    const base::Interner& interner,
    front::List<front::ItemId> methods,
    std::string_view owner
) {
    for (const front::ItemId id : ast.item_lists[methods]) {
        const front::Item& item = ast.items[id];
        const auto* fn = std::get_if<front::FnItem>(&item.data);
        if (fn == nullptr) {
            continue;
        }
        parts.interface += "member:";
        parts.interface += function_header(ast, interner, *fn, item);
        parts.interface += "\n";
        collect_function(parts, ast, interner, *fn, item, owner);
    }
}

InterfaceParts interface_parts(const front::Ast& ast, const base::Interner& interner) {
    InterfaceParts parts;
    parts.interface += "module:";
    parts.interface += join_path(ast, interner, ast.module.path);
    parts.interface += "\n";
    append_attrs(parts.interface, ast, interner, ast.module.attrs);
    parts.interface += "\n";
    append_attrs(parts.interface, ast, interner, ast.module.post_attrs);
    parts.interface += "\n";

    for (const front::Import& import : ast.imports[ast.module.imports]) {
        parts.interface += import.is_pub ? "pub-import:" : "import:";
        parts.interface += import.is_c ? "c:" : "mos:";
        if (import.is_c) {
            if (import.header) {
                parts.interface += interner.resolve(*import.header);
            }
            parts.interface += ":";
            if (import.module) {
                parts.interface += interner.resolve(*import.module);
            }
            if (import.with_source) {
                parts.interface += ":with:";
                parts.interface += interner.resolve(*import.with_source);
            }
            if (import.alias) {
                parts.interface += ":as:";
                parts.interface += interner.resolve(*import.alias);
            }
            if (import.strip_prefix) {
                parts.interface += ":strip:";
                parts.interface += interner.resolve(*import.strip_prefix);
            }
        } else {
            parts.interface += join_path(ast, interner, import.path);
            if (import.alias) {
                parts.interface += ":as:";
                parts.interface += interner.resolve(*import.alias);
            }
        }
        parts.interface += "\n";
    }

    for (const front::ItemId id : ast.item_lists[ast.module.items]) {
        const front::Item& item = ast.items[id];
        const front::ItemData& data = item.data;

        if (const auto* fn = std::get_if<front::FnItem>(&data)) {
            parts.interface += function_header(ast, interner, *fn, item);
            parts.interface += "\n";
            collect_function(parts, ast, interner, *fn, item, {});
            continue;
        }
        if (const auto* decl = std::get_if<front::StructItem>(&data)) {
            parts.interface += item.is_pub ? "pub " : "";
            append_attrs(parts.interface, ast, interner, item.attrs);
            parts.interface += "struct ";
            parts.interface += interner.resolve(decl->name);
            append_generics(parts.interface, ast, interner, decl->generics);
            parts.interface += "(";
            for (const front::Field& field : ast.fields[decl->fields]) {
                parts.interface += field.is_pub ? "pub " : "";
                append_attrs(parts.interface, ast, interner, field.attrs);
                parts.interface += interner.resolve(field.name);
                parts.interface += ":";
                parts.interface += front::dump_type(ast, interner, field.type);
                parts.interface += ",";
            }
            parts.interface += ")";
            for (const front::TypeId conforms : ast.type_lists[decl->conforms]) {
                parts.interface += "+";
                parts.interface += front::dump_type(ast, interner, conforms);
            }
            parts.interface += "\n";
            collect_methods(parts, ast, interner, decl->methods, interner.resolve(decl->name));
            continue;
        }
        if (const auto* decl = std::get_if<front::EnumItem>(&data)) {
            parts.interface += item.is_pub ? "pub " : "";
            append_attrs(parts.interface, ast, interner, item.attrs);
            parts.interface += "enum ";
            parts.interface += interner.resolve(decl->name);
            append_generics(parts.interface, ast, interner, decl->generics);
            parts.interface += "{";
            for (const front::Variant& variant : ast.variants[decl->variants]) {
                append_attrs(parts.interface, ast, interner, variant.attrs);
                parts.interface += interner.resolve(variant.name);
                parts.interface += ":";
                for (const front::TypeId element : ast.type_lists[variant.elements]) {
                    parts.interface += front::dump_type(ast, interner, element);
                    parts.interface += ",";
                }
                for (const front::Field& field : ast.fields[variant.fields]) {
                    parts.interface += interner.resolve(field.name);
                    parts.interface += ":";
                    parts.interface += front::dump_type(ast, interner, field.type);
                    parts.interface += ",";
                }
                parts.interface += ";";
            }
            parts.interface += "}\n";
            continue;
        }
        if (const auto* decl = std::get_if<front::InterfaceItem>(&data)) {
            parts.interface += item.is_pub ? "pub " : "";
            append_attrs(parts.interface, ast, interner, item.attrs);
            parts.interface += "interface ";
            parts.interface += interner.resolve(decl->name);
            append_generics(parts.interface, ast, interner, decl->generics);
            for (const front::TypeId bound : ast.type_lists[decl->bounds]) {
                parts.interface += "+";
                parts.interface += front::dump_type(ast, interner, bound);
            }
            parts.interface += "\n";
            collect_methods(parts, ast, interner, decl->methods, interner.resolve(decl->name));
            continue;
        }
        if (const auto* decl = std::get_if<front::ExtendItem>(&data)) {
            append_attrs(parts.interface, ast, interner, item.attrs);
            parts.interface += "extend ";
            parts.interface += front::dump_type(ast, interner, decl->target);
            append_generics(parts.interface, ast, interner, decl->generics);
            for (const front::TypeId conforms : ast.type_lists[decl->conforms]) {
                parts.interface += "+";
                parts.interface += front::dump_type(ast, interner, conforms);
            }
            parts.interface += "\n";
            collect_methods(parts, ast, interner, decl->methods, {});
            continue;
        }
        if (const auto* decl = std::get_if<front::ConstItem>(&data)) {
            parts.interface += item.is_pub ? "pub " : "";
            append_attrs(parts.interface, ast, interner, item.attrs);
            parts.interface += "const ";
            parts.interface += interner.resolve(decl->name);
            parts.interface += ":";
            parts.interface +=
                decl->type.valid() ? front::dump_type(ast, interner, decl->type) : "";
            parts.interface += "=";
            parts.interface +=
                decl->value.valid() ? front::dump_expr(ast, interner, decl->value) : "";
            parts.interface += "\n";
            continue;
        }
        if (const auto* decl = std::get_if<front::TypeAliasItem>(&data)) {
            parts.interface += item.is_pub ? "pub " : "";
            append_attrs(parts.interface, ast, interner, item.attrs);
            parts.interface += decl->is_distinct ? "distinct " : "type ";
            parts.interface += interner.resolve(decl->name);
            parts.interface += "=";
            parts.interface +=
                decl->aliased.valid() ? front::dump_type(ast, interner, decl->aliased) : "";
            parts.interface += "\n";
            continue;
        }
    }
    return parts;
}

std::uint32_t max_ast_offset(const front::Ast& ast) {
    std::uint32_t maximum = 0;
    const auto take = [&](base::Span span) {
        maximum = std::max(maximum, span.end);
    };
    for (const front::Expr& value : ast.exprs.storage()) {
        take(value.span);
    }
    for (const front::Stmt& value : ast.stmts.storage()) {
        take(value.span);
    }
    for (const front::Type& value : ast.types.storage()) {
        take(value.span);
    }
    for (const front::Pattern& value : ast.patterns.storage()) {
        take(value.span);
    }
    for (const front::Item& value : ast.items.storage()) {
        take(value.span);
    }
    for (const front::Attr& value : ast.attrs.storage()) {
        take(value.span);
    }
    for (const front::Param& value : ast.params.storage()) {
        take(value.span);
    }
    for (const front::GenericParam& value : ast.generic_params.storage()) {
        take(value.span);
    }
    for (const front::Field& value : ast.fields.storage()) {
        take(value.span);
    }
    for (const front::Variant& value : ast.variants.storage()) {
        take(value.span);
    }
    for (const front::FieldInit& value : ast.field_inits.storage()) {
        take(value.span);
    }
    for (const front::FieldPattern& value : ast.field_patterns.storage()) {
        take(value.span);
    }
    for (const front::MatchArm& value : ast.match_arms.storage()) {
        take(value.span);
    }
    for (const front::Import& value : ast.imports.storage()) {
        take(value.span);
    }
    return maximum;
}

void hash_u32(Sha256& hash, std::uint32_t value) {
    std::array<std::byte, 4> bytes{};
    for (std::size_t i = 0; i < 4; ++i) {
        bytes[i] = static_cast<std::byte>((value >> ((3 - i) * 8U)) & 0xffU);
    }
    hash.update(bytes);
}

std::string source_line_hash(std::string_view text, const front::Ast& ast) {
    Sha256 hash;
    const std::uint32_t maximum = max_ast_offset(ast);
    hash_u32(hash, maximum);

    const std::size_t limit = std::min<std::size_t>(maximum, text.size());
    for (std::size_t i = 0; i < limit; ++i) {
        if (text[i] != '\n') {
            continue;
        }
        hash_u32(hash, static_cast<std::uint32_t>(i));
    }
    return hash.finish();
}

}

void fill_module_metadata(
    const ModuleContext& context,
    ModuleSummary& summary,
    std::string_view source_path,
    std::string_view source_text,
    const front::Ast& ast,
    const base::Interner& interner,
    std::span<const std::string> meta_dependencies
) {
    summary.context_hash = context.hash;
    summary.module_path = join_path(ast, interner, ast.module.path);
    if (summary.module_path.empty()) {
        const std::filesystem::path path(source_path);
        summary.module_path = path.stem().string();
    }
    summary.source_path = std::string(source_path);
    summary.source_hash = hash_source_text(source_text);
    summary.token_hash = hash_module_tokens(source_text);
    summary.line_hash = source_line_hash(source_text, ast);

    InterfaceParts parts = interface_parts(ast, interner);
    summary.meta_dependencies.assign(meta_dependencies.begin(), meta_dependencies.end());
    std::ranges::sort(summary.meta_dependencies);
    summary.meta_dependencies.erase(
        std::unique(summary.meta_dependencies.begin(), summary.meta_dependencies.end()),
        summary.meta_dependencies.end()
    );
    std::string meta_material;
    for (const std::string& dependency : summary.meta_dependencies) {
        meta_material += dependency;
        meta_material += "\n";
    }
    const std::string scope = context.hash + "\n--meta-dependencies--\n" + meta_material;
    summary.interface_hash = hash_text(scope + parts.interface);
    summary.codegen_hash =
        hash_text(scope + parts.interface + "\n--generic--\n" + parts.generic_bodies);
    summary.functions = std::move(parts.functions);
    std::ranges::sort(
        summary.functions,
        [](const FunctionSummary& left, const FunctionSummary& right) {
            if (left.name != right.name) {
                return left.name < right.name;
            }
            if (left.signature_hash != right.signature_hash) {
                return left.signature_hash < right.signature_hash;
            }
            return left.body_hash < right.body_hash;
        }
    );

    std::string semantic = front::dump(ast, interner);
    semantic += "\n--modules--\n";
    semantic += summary.module_path;
    semantic += "\n--meta-dependencies--\n";
    semantic += meta_material;
    summary.semantic_hash = hash_text(semantic);

    summary.imports.clear();
    for (const front::Import& import : ast.imports[ast.module.imports]) {
        if (import.is_c) {
            if (import.module) {
                summary.imports.emplace_back(interner.resolve(*import.module));
            }
        } else if (import.path.count != 0) {
            summary.imports.push_back(join_path(ast, interner, import.path));
        }
    }
    std::ranges::sort(summary.imports);
    summary.imports.erase(
        std::unique(summary.imports.begin(), summary.imports.end()),
        summary.imports.end()
    );
}

std::string hash_module_tokens(std::string_view text) {
    base::Diagnostics ignored;
    const std::vector<front::Token> tokens = front::tokenize(base::FileId{0}, text, ignored);
    Sha256 hash;
    for (const front::Token& token : tokens) {
        if (token.kind == front::TokenKind::EndOfFile) {
            continue;
        }
        const std::uint32_t kind = static_cast<std::uint32_t>(token.kind);
        const std::uint32_t start = token.start;
        const std::uint32_t length = token.length;
        const std::array<std::uint32_t, 3> fields{kind, start, length};
        for (const std::uint32_t field : fields) {
            const std::array<std::byte, 4> bytes{
                static_cast<std::byte>((field >> 24U) & 0xffU),
                static_cast<std::byte>((field >> 16U) & 0xffU),
                static_cast<std::byte>((field >> 8U) & 0xffU),
                static_cast<std::byte>(field & 0xffU),
            };
            hash.update(bytes);
        }
        if (token.length <= text.size() - token.start) {
            hash.update(std::as_bytes(std::span(text.substr(token.start, token.length))));
        }
    }
    return hash.finish();
}
std::string hash_source_text(std::string_view text) {
    return hash_text(text);
}

}
