#include "ast/dump/dump.hpp"

#include "ast/dump/dumper.hpp"

#include <type_traits>
#include <variant>

namespace mosaic::front {

void Dumper::expr(ExprId id) {
    const std::size_t base = spine_.size();

    for (;;) {
        const ExprData& data = ast_.exprs[id].data;
        const ExprId inner = spine_child(data);
        if (!inner.valid()) {
            std::visit(
                [this](const auto& node) {
                    if constexpr (!is_spine_node<std::decay_t<decltype(node)>>) {
                        emit(node);
                    }
                },
                data
            );
            break;
        }

        std::visit(
            [this](const auto& node) {
                if constexpr (is_spine_node<std::decay_t<decltype(node)>>) {
                    spine_open(node);
                }
            },
            data
        );
        space();
        spine_.push_back(id);
        id = inner;
    }

    while (spine_.size() > base) {
        const ExprId outer = spine_.back();
        spine_.pop_back();
        std::visit(
            [this](const auto& node) {
                if constexpr (is_spine_node<std::decay_t<decltype(node)>>) {
                    spine_close(node);
                }
            },
            ast_.exprs[outer].data
        );
    }
}

void Dumper::type(TypeId id) {
    std::visit(
        [this](const auto& node) {
            emit(node);
        },
        ast_.types[id].data
    );
}

void Dumper::pattern(PatternId id) {
    std::visit(
        [this](const auto& node) {
            emit(node);
        },
        ast_.patterns[id].data
    );
}

void Dumper::name(base::Symbol symbol) {
    out_ += interner_.resolve(symbol);
}

void Dumper::string_name(base::Symbol symbol) {
    out_ += '"';
    for (const char character : interner_.resolve(symbol)) {
        switch (character) {
        case '"':
        case '\\':
            out_ += '\\';
            out_ += character;
            break;
        case '\n':
            out_ += "\\n";
            break;
        case '\r':
            out_ += "\\r";
            break;
        case '\t':
            out_ += "\\t";
            break;
        default:
            out_ += character;
            break;
        }
    }
    out_ += '"';
}

void Dumper::path(List<base::Symbol> segments) {
    bool first = true;
    for (const base::Symbol segment : ast_.symbol_lists[segments]) {
        if (!first) {
            out_ += '.';
        }
        first = false;
        name(segment);
    }
}

void Dumper::open(std::string_view tag) {
    out_ += '(';
    out_ += tag;
}

void Dumper::close() {
    out_ += ')';
}

void Dumper::space() {
    out_ += ' ';
}

void Dumper::child(ExprId id) {
    space();
    expr(id);
}

void Dumper::optional_child(ExprId id) {
    space();
    if (id.valid()) {
        expr(id);
    } else {
        out_ += '-';
    }
}

void Dumper::optional_type(TypeId id) {
    space();
    if (id.valid()) {
        type(id);
    } else {
        out_ += '-';
    }
}

void Dumper::optional_label(std::optional<base::Symbol> label) {
    if (label) {
        space();
        name(*label);
    }
}

void Dumper::expr_list(List<ExprId> list) {
    for (const ExprId id : ast_.expr_lists[list]) {
        child(id);
    }
}

void Dumper::type_args(List<TypeId> list) {
    if (list.empty()) {
        return;
    }

    out_ += '<';
    bool first = true;
    for (const TypeId id : ast_.type_lists[list]) {
        if (!first) {
            out_ += ',';
        }
        first = false;
        type(id);
    }
    out_ += '>';
}

void Dumper::type_list(List<TypeId> list) {
    for (const TypeId id : ast_.type_lists[list]) {
        space();
        type(id);
    }
}

void Dumper::stmt(StmtId id) {
    std::visit(
        [this](const auto& node) {
            emit(node);
        },
        ast_.stmts[id].data
    );
}

std::string dump(const Ast& ast, const base::Interner& interner) {
    Dumper dumper(ast, interner);
    dumper.module();
    return dumper.take();
}

std::string dump_expr(const Ast& ast, const base::Interner& interner, ExprId id) {
    Dumper dumper(ast, interner);
    dumper.expr(id);
    return dumper.take();
}

std::string dump_type(const Ast& ast, const base::Interner& interner, TypeId id) {
    Dumper dumper(ast, interner);
    dumper.type(id);
    return dumper.take();
}

std::string dump_pattern(const Ast& ast, const base::Interner& interner, PatternId id) {
    Dumper dumper(ast, interner);
    dumper.pattern(id);
    return dumper.take();
}

}
