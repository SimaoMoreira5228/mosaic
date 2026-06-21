#include "lsp/features/navigation/folding.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "ast/ast.hpp"
#include "ast/expr.hpp"
#include "ast/item.hpp"
#include "lsp/analysis/semantic.hpp"
#include "lsp/protocol/params.hpp"
#include "lsp/protocol/position.hpp"
#include "lsp/server.hpp"
#include "source_map.hpp"
#include "span.hpp"

namespace mosaic::lsp {

namespace {

struct Fold {
    std::uint32_t start_line = 0;
    std::uint32_t end_line = 0;
};

void add_fold(std::vector<Fold>& folds, const base::SourceFile& file, base::Span span) {
    if (span.empty()) {
        return;
    }

    Range range = range_of(file, span);
    if (range.end.character == 0 && range.end.line > range.start.line) {
        --range.end.line;
    }
    if (range.end.line <= range.start.line) {
        return;
    }

    for (const Fold& existing : folds) {
        if (existing.start_line == range.start.line && existing.end_line == range.end.line) {
            return;
        }
    }
    folds.push_back(Fold{.start_line = range.start.line, .end_line = range.end.line});
}

bool folds_item(const front::Item& item) {
    return std::holds_alternative<front::FnItem>(item.data) ||
        std::holds_alternative<front::StructItem>(item.data) ||
        std::holds_alternative<front::EnumItem>(item.data) ||
        std::holds_alternative<front::TestItem>(item.data);
}

std::vector<Fold>
collect_folds(const driver::Compilation& compilation, const UnitContext& context) {
    const front::Ast& ast = *context.ast;
    const base::SourceFile& file = compilation.sources.file(context.file);
    std::vector<Fold> folds;

    for (std::size_t i = 0; i < ast.items.size(); ++i) {
        const front::Item& item = ast.items[front::ItemId{static_cast<std::uint32_t>(i)}];
        if (folds_item(item)) {
            add_fold(folds, file, item.span);
        }
    }

    for (std::size_t i = 0; i < ast.exprs.size(); ++i) {
        const front::Expr& expr = ast.exprs[front::ExprId{static_cast<std::uint32_t>(i)}];
        if (std::holds_alternative<front::BlockExpr>(expr.data)) {
            add_fold(folds, file, expr.span);
        }
    }

    std::ranges::sort(folds, [](const Fold& lhs, const Fold& rhs) {
        if (lhs.start_line != rhs.start_line) {
            return lhs.start_line < rhs.start_line;
        }
        return lhs.end_line < rhs.end_line;
    });
    return folds;
}

}

Json folding_ranges_result(const driver::Compilation& compilation, std::string_view document_uri) {
    const std::optional<UnitContext> context = find_unit(compilation, document_uri);
    if (!context || context->ast == nullptr) {
        return Json::array();
    }

    Json result = Json::array();
    for (const Fold& fold : collect_folds(compilation, *context)) {
        Json item = Json::object();
        item.set("startLine", Json::integer(static_cast<std::int64_t>(fold.start_line)));
        item.set("endLine", Json::integer(static_cast<std::int64_t>(fold.end_line)));
        result.push(std::move(item));
    }
    return result;
}

void Server::folding_range_request(const Json& id, const Json* params) {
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

    respond(id, folding_ranges_result(snapshot.compilation, uri));
}

}
