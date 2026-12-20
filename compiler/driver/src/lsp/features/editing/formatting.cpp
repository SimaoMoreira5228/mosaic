#include "lsp/features/editing/formatting.hpp"

#include <string>
#include <string_view>
#include <utility>

#include "diagnostics.hpp"
#include "format.hpp"
#include "lsp/protocol/params.hpp"
#include "lsp/protocol/position.hpp"
#include "lsp/protocol/uri.hpp"
#include "lsp/server.hpp"
#include "source_map.hpp"

namespace mosaic::lsp {

Json formatting_result(std::string_view document_uri, std::string_view text) {
    base::SourceMap sources;
    const auto added = sources.add(std::string(uri_to_path(document_uri)), std::string(text));
    if (!added) {
        return Json::null();
    }

    const base::SourceFile& file = sources.file(*added);
    base::Diagnostics diagnostics;
    const auto formatted = fmt::format_source(*added, file.text(), diagnostics);
    if (!formatted) {
        return Json::null();
    }
    if (*formatted == text) {
        return Json::array();
    }

    Json edit = Json::object();
    edit.set(
        "range",
        range_json(
            Range{
                .start = Position{.line = 0, .character = 0},
                .end = position_at(file, static_cast<std::uint32_t>(file.text().size())),
            }
        )
    );
    edit.set("newText", Json::string(*formatted));

    Json result = Json::array();
    result.push(std::move(edit));
    return result;
}

void Server::formatting_request(const Json& id, const Json* params) {
    const std::string uri = string_field(field(params, "textDocument"), "uri");
    const auto found = documents_.find(uri);
    if (uri.empty() || found == documents_.end()) {
        respond(id, Json::null());
        return;
    }

    respond(id, formatting_result(uri, found->second.text));
}

}
