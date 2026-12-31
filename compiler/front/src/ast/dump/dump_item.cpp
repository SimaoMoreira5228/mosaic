#include "ast/dump/dumper.hpp"

#include <variant>

namespace mosaic::front {

void Dumper::module() {
    const Module& module = ast_.module;

    if (module.has_declaration) {
        out_ += "(module ";
        path(module.path);
        out_ += ")\n";
    }

    for (const Import& import : ast_.imports[module.imports]) {
        emit(import);
        out_ += '\n';
    }

    for (const ItemId id : ast_.item_lists[module.items]) {
        item(id, 0);
        out_ += '\n';
    }
}

void Dumper::emit(const Import& import) {
    open(import.is_pub ? "pub import" : "import");

    if (import.header) {
        out_ += " c \"";
        name(*import.header);
        out_ += '"';
    } else {
        space();
        path(import.path);
    }

    if (import.with_source) {
        out_ += " with ";
        string_name(*import.with_source);
    }

    if (import.alias) {
        out_ += " as ";
        name(*import.alias);
    }

    if (import.strip_prefix) {
        out_ += " strip ";
        string_name(*import.strip_prefix);
    }

    close();
}

void Dumper::emit(const PathType& node) {
    path(node.segments);
    type_args(node.generics);
}

void Dumper::emit(const RefType& node) {
    open(node.is_mut ? "&mut" : "&");
    space();
    type(node.inner);
    close();
}

void Dumper::emit(const RawType& node) {
    open("raw");
    space();
    type(node.inner);
    close();
}

void Dumper::emit(const ArrayType& node) {
    open("array");
    space();
    type(node.element);
    child(node.length);
    close();
}

void Dumper::emit(const FnPtrType& node) {
    open(node.is_once ? "fnoncebound" : node.is_bound ? "fnbound" : "fnptr");
    out_ += " (";

    bool first = true;
    for (const TypeId id : ast_.type_lists[node.params]) {
        if (!first) {
            space();
        }
        first = false;
        type(id);
    }

    out_ += ')';
    optional_type(node.ret);
    close();
}

void Dumper::emit(const ConstType& node) {
    open("const");
    space();
    child(node.value);
    close();
}

void Dumper::emit(const ErrorType&) {
    out_ += "(error)";
}

void Dumper::emit(const WildcardPattern&) {
    out_ += '_';
}

void Dumper::emit(const BindingPattern& node) {
    const bool reference = node.mode != BindingMode::Value;
    if (!reference && !node.is_mut) {
        name(node.name);
        return;
    }

    if (reference) {
        open("ref");
        if (node.mode == BindingMode::RefMut) {
            space();
            out_ += "mut";
        }
        space();
        name(node.name);
        close();
        return;
    }

    open("mut");
    space();
    name(node.name);
    close();
}

void Dumper::emit(const LiteralPattern& node) {
    if (node.negated) {
        out_ += '-';
    }
    name(node.literal.text);
}

void Dumper::emit(const PathPattern& node) {
    path(node.segments);
}

void Dumper::emit(const VariantPattern& node) {
    out_ += '(';
    path(node.segments);
    for (const PatternId id : ast_.pattern_lists[node.elements]) {
        space();
        pattern(id);
    }
    close();
}

void Dumper::emit(const StructPattern& node) {
    open("struct");
    space();
    path(node.segments);

    for (const FieldPattern& field : ast_.field_patterns[node.fields]) {
        space();
        if (!field.pattern.valid()) {
            name(field.name);
            continue;
        }

        out_ += '(';
        name(field.name);
        space();
        pattern(field.pattern);
        out_ += ')';
    }

    if (node.has_rest) {
        out_ += " ..";
    }
    close();
}

void Dumper::emit(const OrPattern& node) {
    open("or");
    for (const PatternId id : ast_.pattern_lists[node.alternatives]) {
        space();
        pattern(id);
    }
    close();
}

void Dumper::emit(const ErrorPattern&) {
    out_ += "(error)";
}

void Dumper::generics(List<GenericParam> list) {
    if (list.empty()) {
        return;
    }

    out_ += '<';
    bool first = true;
    for (const GenericParam& param : ast_.generic_params[list]) {
        if (!first) {
            out_ += ',';
        }
        first = false;
        if (param.is_const) {
            out_ += "const ";
        }
        name(param.name);
        if (param.is_const) {
            out_ += ':';
            type(param.type);
            continue;
        }

        bool first_bound = true;
        for (const TypeId bound : ast_.type_lists[param.bounds]) {
            out_ += first_bound ? ':' : '+';
            first_bound = false;
            type(bound);
        }
    }
    out_ += '>';
}

void Dumper::conformance(List<TypeId> list) {
    if (list.empty()) {
        return;
    }

    out_ += " :";
    type_list(list);
}

void Dumper::typed_field(const Field& field) {
    name(field.name);
    out_ += ':';
    type(field.type);
}

void Dumper::members(List<ItemId> methods, int depth) {
    for (const ItemId id : ast_.item_lists[methods]) {
        out_ += '\n';
        item(id, depth + 1);
    }
}

void Dumper::indent(int depth) {
    out_.append(static_cast<std::size_t>(depth) * 2, ' ');
}

void Dumper::item(ItemId id, int depth) {
    const Item& node = ast_.items[id];
    indent(depth);

    std::visit(
        [this, &node, depth](const auto& data) {
            emit(data, node, depth);
        },
        node.data
    );
}

void Dumper::attr_list(List<Attr> list) {
    for (const Attr& attr : ast_.attrs[list]) {
        out_ += " @";
        const auto segments = ast_.symbol_lists[attr.path];
        for (std::size_t i = 0; i < segments.size(); ++i) {
            if (i != 0) {
                out_ += '.';
            }
            name(segments[i]);
        }
        if (!attr.args.empty()) {
            out_ += '(';
            bool first = true;
            for (const ExprId arg : ast_.expr_lists[attr.args]) {
                if (!first) {
                    out_ += ',';
                }
                first = false;
                expr(arg);
            }
            out_ += ')';
        }
    }
}

void Dumper::item_head(std::string_view tag, const Item& owner) {
    open(tag);
    attr_list(owner.attrs);

    if (owner.is_pub) {
        out_ += " pub";
    }
}

void Dumper::emit(const FnItem& node, const Item& owner, int) {
    item_head(node.is_generator ? "generator" : "fn", owner);

    if (node.is_static) {
        out_ += " static";
    }
    if (node.is_unsafe) {
        out_ += " unsafe";
    }
    if (node.is_const) {
        out_ += " const";
    }
    if (node.is_extern_c) {
        out_ += " extern \"C\"";
    }

    space();
    name(node.name);
    generics(node.generics);

    out_ += " (";
    bool first = true;
    if (node.receiver != Receiver::None) {
        first = false;
        out_ += node.receiver == Receiver::Value ? "self"
            : node.receiver == Receiver::Ref     ? "&self"
                                                 : "&mut self";
    }
    for (const Param& param : ast_.params[node.params]) {
        if (!first) {
            space();
        }
        first = false;
        name(param.name);
        out_ += ':';
        type(param.type);
        if (param.default_value.valid()) {
            out_ += '=';
            child(param.default_value);
        }
    }
    out_ += ')';

    if (node.ret.valid()) {
        out_ += " -> ";
        type(node.ret);
    }

    if (node.body.valid()) {
        child(node.body);
    }

    close();
}

void Dumper::emit(const StructItem& node, const Item& owner, int depth) {
    item_head(node.is_attribute ? "attribute" : "struct", owner);
    space();
    name(node.name);
    generics(node.generics);
    conformance(node.conforms);

    for (const Field& field : ast_.fields[node.fields]) {
        out_ += '\n';
        indent(depth + 1);
        open("field");
        if (field.is_pub) {
            out_ += " pub";
        }
        space();
        typed_field(field);
        close();
    }

    members(node.methods, depth);
    close();
}

void Dumper::emit(const EnumItem& node, const Item& owner, int) {
    item_head("enum", owner);
    space();
    name(node.name);
    generics(node.generics);
    conformance(node.conforms);

    for (const Variant& variant : ast_.variants[node.variants]) {
        space();
        if (variant.kind == VariantKind::Unit) {
            name(variant.name);
            continue;
        }

        out_ += '(';
        name(variant.name);
        if (variant.kind == VariantKind::Tuple) {
            type_list(variant.elements);
        } else {
            for (const Field& field : ast_.fields[variant.fields]) {
                space();
                typed_field(field);
            }
        }
        close();
    }

    close();
}

void Dumper::emit(const InterfaceItem& node, const Item& owner, int depth) {
    item_head("interface", owner);
    space();
    name(node.name);
    generics(node.generics);
    conformance(node.bounds);

    members(node.methods, depth);
    close();
}

void Dumper::emit(const ExtendItem& node, const Item& owner, int depth) {
    item_head("extend", owner);
    generics(node.generics);
    space();
    type(node.target);
    conformance(node.conforms);

    members(node.methods, depth);
    close();
}

void Dumper::emit(const ConstItem& node, const Item& owner, int) {
    item_head("const", owner);
    space();
    name(node.name);
    space();
    type(node.type);
    child(node.value);
    close();
}

void Dumper::emit(const TypeAliasItem& node, const Item& owner, int) {
    item_head(node.is_distinct ? "distinct" : "type", owner);
    space();
    name(node.name);
    space();
    type(node.aliased);
    close();
}

void Dumper::emit(const TestItem& node, const Item& owner, int) {
    item_head("test", owner);
    space();
    string_name(node.name);
    child(node.body);
    close();
}

void Dumper::emit(const ErrorItem&, const Item&, int) {
    out_ += "(error-item)";
}

}
