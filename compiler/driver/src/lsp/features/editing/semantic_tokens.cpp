#include "lsp/features/editing/semantic_tokens.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "ast/ast.hpp"
#include "ast/expr.hpp"
#include "ast/item.hpp"
#include "ast/pattern.hpp"
#include "ast/ty.hpp"
#include "def/def.hpp"
#include "diagnostics.hpp"
#include "lexer/lexer.hpp"
#include "lsp/analysis/semantic.hpp"
#include "lsp/features/navigation/symbols.hpp"
#include "lsp/protocol/position.hpp"
#include "package/package.hpp"
#include "resolve/resolution.hpp"
#include "source_map.hpp"
#include "span.hpp"
#include "types/core/typed.hpp"

namespace mosaic::lsp {

namespace {

enum class TokenType : std::uint8_t {
    Namespace,
    Type,
    Enum,
    EnumMember,
    Struct,
    TypeParameter,
    Parameter,
    Variable,
    Property,
    Function,
    Method,
    Keyword,
    String,
    Number,
    Operator,
    Comment,
};

constexpr std::array<std::string_view, 16> token_type_names{
    "namespace",
    "type",
    "enum",
    "enumMember",
    "struct",
    "typeParameter",
    "parameter",
    "variable",
    "property",
    "function",
    "method",
    "keyword",
    "string",
    "number",
    "operator",
    "comment",
};

struct Candidate {
    std::uint32_t start = 0;
    std::uint32_t length = 0;
    TokenType type = TokenType::Variable;
};

bool is_operator(front::TokenKind kind) {
    switch (kind) {
    case front::TokenKind::DotDot:
    case front::TokenKind::Arrow:
    case front::TokenKind::FatArrow:
    case front::TokenKind::Plus:
    case front::TokenKind::Minus:
    case front::TokenKind::Star:
    case front::TokenKind::Slash:
    case front::TokenKind::Percent:
    case front::TokenKind::Amp:
    case front::TokenKind::AmpAmp:
    case front::TokenKind::Pipe:
    case front::TokenKind::PipePipe:
    case front::TokenKind::Caret:
    case front::TokenKind::Bang:
    case front::TokenKind::Tilde:
    case front::TokenKind::Less:
    case front::TokenKind::Greater:
    case front::TokenKind::LessEqual:
    case front::TokenKind::GreaterEqual:
    case front::TokenKind::EqualEqual:
    case front::TokenKind::BangEqual:
    case front::TokenKind::ShiftLeft:
    case front::TokenKind::ShiftRight:
    case front::TokenKind::Equal:
    case front::TokenKind::PlusEqual:
    case front::TokenKind::MinusEqual:
    case front::TokenKind::StarEqual:
    case front::TokenKind::SlashEqual:
    case front::TokenKind::PercentEqual:
    case front::TokenKind::AmpEqual:
    case front::TokenKind::PipeEqual:
    case front::TokenKind::CaretEqual:
    case front::TokenKind::ShiftLeftEqual:
    case front::TokenKind::ShiftRightEqual:
        return true;
    default:
        return false;
    }
}

TokenType type_of_def(sema::DefKind kind) {
    switch (kind) {
    case sema::DefKind::Fn:
        return TokenType::Function;
    case sema::DefKind::Method:
        return TokenType::Method;
    case sema::DefKind::Struct:
        return TokenType::Struct;
    case sema::DefKind::Enum:
        return TokenType::Enum;
    case sema::DefKind::Variant:
        return TokenType::EnumMember;
    case sema::DefKind::Const:
        return TokenType::Variable;
    case sema::DefKind::Interface:
    case sema::DefKind::TypeAlias:
    case sema::DefKind::Extend:
    case sema::DefKind::Builtin:
        return TokenType::Type;
    case sema::DefKind::CNamespace:
        return TokenType::Namespace;
    }
    return TokenType::Type;
}

TokenType type_of_local(sema::LocalKind kind) {
    switch (kind) {
    case sema::LocalKind::Param:
    case sema::LocalKind::Receiver:
    case sema::LocalKind::ClosureParam:
        return TokenType::Parameter;
    case sema::LocalKind::Binding:
    case sema::LocalKind::ImplicitIt:
        return TokenType::Variable;
    }
    return TokenType::Variable;
}

void push_candidate(
    std::vector<Candidate>& out,
    base::Span span,
    TokenType type,
    std::uint32_t text_size
) {
    if (span.start >= text_size) {
        return;
    }

    const std::uint32_t end = std::min(span.end, text_size);
    if (end <= span.start) {
        return;
    }

    out.push_back(
        Candidate{
            .start = span.start,
            .length = end - span.start,
            .type = type,
        }
    );
}

TokenType type_of_resolution(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const sema::Resolution& resolution,
    std::uint32_t offset
) {
    switch (resolution.kind) {
    case sema::ResKind::Local: {
        const std::optional<std::uint32_t> index =
            local_index(context, base::Span{offset, offset}, resolution);
        if (index && *index < context.resolution->locals.size()) {
            return type_of_local(context.resolution->locals[*index].kind);
        }
        return TokenType::Variable;
    }
    case sema::ResKind::Field:
    case sema::ResKind::CMember:
        return TokenType::Property;
    case sema::ResKind::GenericParam:
        return TokenType::TypeParameter;
    case sema::ResKind::Module:
    case sema::ResKind::CNamespace:
        return TokenType::Namespace;
    case sema::ResKind::SelfType:
        return TokenType::Type;
    case sema::ResKind::Item:
    case sema::ResKind::Builtin: {
        const sema::DefId def{resolution.id};
        if (def.value < compilation.resolved.package.defs.size()) {
            return type_of_def(compilation.resolved.package.defs[def].kind);
        }
        return TokenType::Type;
    }
    case sema::ResKind::Unresolved:
        break;
    }
    return TokenType::Variable;
}

void collect_lexical(const base::SourceFile& file, std::vector<Candidate>& out) {
    base::Diagnostics quiet;
    const std::vector<front::Token> tokens =
        front::tokenize_with_trivia(base::FileId{0}, file.text(), quiet);
    const std::uint32_t text_size = static_cast<std::uint32_t>(file.text().size());

    for (const front::Token& token : tokens) {
        const base::Span span = token.span();
        switch (token.kind) {
        case front::TokenKind::Integer:
        case front::TokenKind::Float:
            push_candidate(out, span, TokenType::Number, text_size);
            break;
        case front::TokenKind::String:
        case front::TokenKind::CString:
        case front::TokenKind::Char:
            push_candidate(out, span, TokenType::String, text_size);
            break;
        case front::TokenKind::LineComment:
        case front::TokenKind::BlockComment:
            push_candidate(out, span, TokenType::Comment, text_size);
            break;
        case front::TokenKind::Identifier:
        case front::TokenKind::EndOfFile:
        case front::TokenKind::Unknown:
            break;
        default:
            if (is_operator(token.kind)) {
                push_candidate(out, span, TokenType::Operator, text_size);
            } else if (front::keyword_kind(file.slice(span)).has_value()) {
                push_candidate(out, span, TokenType::Keyword, text_size);
            }
            break;
        }
    }
}

void collect_declarations(
    const driver::Compilation& compilation,
    const UnitContext& context,
    std::vector<Candidate>& out,
    std::uint32_t text_size
) {
    const sema::Package& package = compilation.resolved.package;
    const front::Ast& ast = *context.ast;

    for (std::size_t i = 0; i < package.defs.size(); ++i) {
        const sema::Def& def = package.defs[sema::DefId{static_cast<std::uint32_t>(i)}];
        if (def.unit != context.unit || def.name_span.empty()) {
            continue;
        }
        push_candidate(out, def.name_span, type_of_def(def.kind), text_size);
    }

    for (std::size_t i = 0; i < ast.items.size(); ++i) {
        const front::Item& item = ast.items[front::ItemId{static_cast<std::uint32_t>(i)}];

        const auto add_generics = [&](front::List<front::GenericParam> list) {
            for (const front::GenericParam& generic : ast.generic_params[list]) {
                push_candidate(out, generic.name_span, TokenType::TypeParameter, text_size);
            }
        };

        if (const auto* fn = std::get_if<front::FnItem>(&item.data)) {
            add_generics(fn->generics);
            for (const front::Param& param : ast.params[fn->params]) {
                push_candidate(out, param.name_span, TokenType::Parameter, text_size);
            }
            continue;
        }

        if (const auto* decl = std::get_if<front::StructItem>(&item.data)) {
            add_generics(decl->generics);
            for (const front::Field& field : ast.fields[decl->fields]) {
                push_candidate(out, field.name_span, TokenType::Property, text_size);
            }
            continue;
        }

        if (const auto* decl = std::get_if<front::EnumItem>(&item.data)) {
            add_generics(decl->generics);
            for (const front::Variant& variant : ast.variants[decl->variants]) {
                for (const front::Field& field : ast.fields[variant.fields]) {
                    push_candidate(out, field.name_span, TokenType::Property, text_size);
                }
            }
            continue;
        }

        if (const auto* decl = std::get_if<front::InterfaceItem>(&item.data)) {
            add_generics(decl->generics);
            continue;
        }

        if (const auto* decl = std::get_if<front::ExtendItem>(&item.data)) {
            add_generics(decl->generics);
        }
    }
}

void collect_pattern_declarations(
    const UnitContext& context,
    std::vector<Candidate>& out,
    std::uint32_t text_size
) {
    const front::Ast& ast = *context.ast;

    for (std::size_t i = 0; i < ast.patterns.size(); ++i) {
        const auto index = static_cast<std::uint32_t>(i);
        const front::Pattern& pattern = ast.patterns[front::PatternId{index}];
        const auto* binding = std::get_if<front::BindingPattern>(&pattern.data);
        if (binding == nullptr) {
            continue;
        }

        TokenType type = TokenType::Variable;
        const sema::Resolution& resolution = context.resolution->patterns[index];
        if (resolution.kind == sema::ResKind::Local) {
            const std::optional<std::uint32_t> local =
                local_index(context, pattern.span, resolution);
            if (local && *local < context.resolution->locals.size()) {
                type = type_of_local(context.resolution->locals[*local].kind);
            }
        }

        push_candidate(out, binding->name_span, type, text_size);
    }
}

void collect_expression_names(
    const driver::Compilation& compilation,
    const UnitContext& context,
    std::vector<Candidate>& out,
    std::uint32_t text_size
) {
    const front::Ast& ast = *context.ast;
    const std::uint32_t name_count = static_cast<std::uint32_t>(ast.exprs.size());

    for (std::uint32_t index = 0; index < name_count; ++index) {
        const front::Expr& expr = ast.exprs[front::ExprId{index}];
        const sema::Resolution& resolution = context.resolution->exprs[index];

        if (const auto* name = std::get_if<front::NameExpr>(&expr.data)) {
            const base::Span span{
                .start = expr.span.start,
                .end = expr.span.start +
                    static_cast<std::uint32_t>(compilation.interner.resolve(name->name).size()),
            };
            push_candidate(
                out,
                span,
                type_of_resolution(compilation, context, resolution, expr.span.start),
                text_size
            );
            continue;
        }

        if (const auto* field = std::get_if<front::FieldExpr>(&expr.data)) {
            if (field->name_offset == 0) {
                continue;
            }
            const base::Span span{
                .start = field->name_offset,
                .end = field->name_offset +
                    static_cast<std::uint32_t>(compilation.interner.resolve(field->name).size()),
            };

            TokenType type = TokenType::Property;
            if (resolution.kind != sema::ResKind::Unresolved) {
                type = type_of_resolution(compilation, context, resolution, span.start);
            } else {
                const Node node{.kind = NodeKind::Expr, .index = index, .span = expr.span};
                if (!member_field_target(compilation, context, node)) {
                    continue;
                }
            }

            push_candidate(out, span, type, text_size);
            continue;
        }

        const auto* call = std::get_if<front::MethodCallExpr>(&expr.data);
        if (call == nullptr || call->name_offset == 0) {
            continue;
        }

        const base::Span span{
            .start = call->name_offset,
            .end = call->name_offset +
                static_cast<std::uint32_t>(compilation.interner.resolve(call->name).size()),
        };

        TokenType type = TokenType::Method;
        if (index >= context.types->methods.size() || !context.types->methods[index].valid()) {
            type = type_of_resolution(compilation, context, resolution, span.start);
        }

        push_candidate(out, span, type, text_size);
    }

    const std::uint32_t type_count = static_cast<std::uint32_t>(ast.types.size());
    for (std::uint32_t index = 0; index < type_count; ++index) {
        const front::Type& type = ast.types[front::TypeId{index}];
        const auto* path = std::get_if<front::PathType>(&type.data);
        if (path == nullptr) {
            continue;
        }

        const std::span<const base::Symbol> segments = ast.symbol_lists[path->segments];
        if (segments.size() != 1) {
            continue;
        }

        const base::Span span{
            .start = type.span.start,
            .end = type.span.start +
                static_cast<std::uint32_t>(compilation.interner.resolve(segments.front()).size()),
        };
        push_candidate(
            out,
            span,
            type_of_resolution(compilation, context, context.resolution->types[index], span.start),
            text_size
        );
    }
}

void collect_literal_names(
    const UnitContext& context,
    std::vector<Candidate>& out,
    std::uint32_t text_size
) {
    const front::Ast& ast = *context.ast;

    for (std::size_t i = 0; i < ast.exprs.size(); ++i) {
        const front::Expr& expr = ast.exprs[front::ExprId{static_cast<std::uint32_t>(i)}];
        const auto* literal = std::get_if<front::StructLiteralExpr>(&expr.data);
        if (literal == nullptr) {
            continue;
        }

        for (const front::FieldInit& init : ast.field_inits[literal->fields]) {
            push_candidate(out, init.name_span, TokenType::Property, text_size);
        }
    }

    for (std::size_t i = 0; i < ast.patterns.size(); ++i) {
        const front::Pattern& pattern =
            ast.patterns[front::PatternId{static_cast<std::uint32_t>(i)}];
        const auto* structural = std::get_if<front::StructPattern>(&pattern.data);
        if (structural == nullptr) {
            continue;
        }

        for (const front::FieldPattern& field : ast.field_patterns[structural->fields]) {
            push_candidate(out, field.name_span, TokenType::Property, text_size);
        }
    }
}

void sort_and_trim(std::vector<Candidate>& candidates) {
    std::ranges::sort(candidates, [](const Candidate& lhs, const Candidate& rhs) {
        if (lhs.start != rhs.start) {
            return lhs.start < rhs.start;
        }
        return lhs.length > rhs.length;
    });

    std::size_t kept = 0;
    std::uint32_t end = 0;
    for (const Candidate& candidate : candidates) {
        if (candidate.start < end) {
            continue;
        }
        candidates[kept++] = candidate;
        end = candidate.start + candidate.length;
    }
    candidates.resize(kept);
}

std::vector<std::uint32_t>
encode(const base::SourceFile& file, const std::vector<Candidate>& tokens) {
    std::vector<std::uint32_t> data;
    data.reserve(tokens.size() * 5);

    const std::string_view text = file.text();
    std::uint32_t previous_line = 0;
    std::uint32_t previous_character = 0;

    for (const Candidate& token : tokens) {
        std::uint32_t cursor = token.start;
        const std::uint32_t token_end = token.start + token.length;

        while (cursor < token_end) {
            const Position start = position_at(file, cursor);
            const std::size_t newline = text.find('\n', cursor);
            const std::uint32_t line_end = newline == std::string_view::npos
                ? static_cast<std::uint32_t>(text.size())
                : static_cast<std::uint32_t>(newline);
            const std::uint32_t stop = std::min(token_end, line_end);

            if (stop > cursor) {
                const Position end = position_at(file, stop);
                const std::uint32_t length =
                    end.line == start.line ? end.character - start.character : 0;

                if (length > 0) {
                    const std::uint32_t line_delta = start.line - previous_line;
                    const std::uint32_t character_delta =
                        line_delta == 0 ? start.character - previous_character : start.character;

                    data.push_back(line_delta);
                    data.push_back(character_delta);
                    data.push_back(length);
                    data.push_back(static_cast<std::uint32_t>(token.type));
                    data.push_back(0);

                    previous_line = start.line;
                    previous_character = start.character;
                }
            }

            if (newline == std::string_view::npos) {
                break;
            }
            cursor = line_end + 1;
        }
    }

    return data;
}

std::vector<std::uint32_t>
semantic_token_data(const driver::Compilation& compilation, std::string_view document_uri) {
    const std::optional<UnitContext> context = find_unit(compilation, document_uri);
    if (!context || context->ast == nullptr) {
        return {};
    }

    const base::SourceFile& file = compilation.sources.file(context->file);
    const std::uint32_t text_size = static_cast<std::uint32_t>(file.text().size());

    std::vector<Candidate> tokens;
    tokens.reserve(
        context->ast->exprs.size() + context->ast->types.size() + context->ast->patterns.size() +
        text_size / 4 + 32
    );

    collect_lexical(file, tokens);
    collect_declarations(compilation, *context, tokens, text_size);
    collect_pattern_declarations(*context, tokens, text_size);
    collect_expression_names(compilation, *context, tokens, text_size);
    collect_literal_names(*context, tokens, text_size);

    sort_and_trim(tokens);
    return encode(file, tokens);
}

}

std::span<const std::string_view> semantic_token_types() {
    return token_type_names;
}

Json semantic_tokens_result(const driver::Compilation& compilation, std::string_view document_uri) {
    Json data = Json::array();
    for (const std::uint32_t value : semantic_token_data(compilation, document_uri)) {
        data.push(Json::integer(static_cast<std::int64_t>(value)));
    }

    Json result = Json::object();
    result.set("data", std::move(data));
    return result;
}

}
