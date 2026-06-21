#include "lsp/protocol/params.hpp"

#include <algorithm>
#include <utility>

namespace mosaic::lsp {

const Json* field(const Json* object, std::string_view name) {
    return object != nullptr ? object->find(name) : nullptr;
}

std::string string_field(const Json* object, std::string_view name, std::string fallback) {
    const Json* value = field(object, name);
    if (value == nullptr || !value->is_string()) {
        return fallback;
    }
    return value->as_string();
}

std::int64_t integer_field(const Json* object, std::string_view name, std::int64_t fallback) {
    const Json* value = field(object, name);
    if (value == nullptr || !value->is_number()) {
        return fallback;
    }
    return value->as_integer(fallback);
}

bool bool_field(const Json* object, std::string_view name, bool fallback) {
    const Json* value = field(object, name);
    if (value == nullptr || !value->is_bool()) {
        return fallback;
    }
    return value->as_bool(fallback);
}

Position position_of(const Json* object) {
    const std::int64_t line = std::max<std::int64_t>(0, integer_field(object, "line"));
    const std::int64_t character = std::max<std::int64_t>(0, integer_field(object, "character"));
    return Position{
        .line = static_cast<std::uint32_t>(line),
        .character = static_cast<std::uint32_t>(character),
    };
}

Position position_field(const Json* params) {
    return position_of(field(params, "position"));
}

Range range_field(const Json* params) {
    const Json* range = field(params, "range");
    return Range{
        .start = position_of(field(range, "start")),
        .end = position_of(field(range, "end")),
    };
}

Json position_json(const Position& position) {
    Json json = Json::object();
    json.set("line", Json::integer(static_cast<std::int64_t>(position.line)));
    json.set("character", Json::integer(static_cast<std::int64_t>(position.character)));
    return json;
}

Json range_json(const Range& range) {
    Json json = Json::object();
    json.set("start", position_json(range.start));
    json.set("end", position_json(range.end));
    return json;
}

Json workspace_edit_json(const WorkspaceEdit& edit) {
    Json changes = Json::array();
    for (const TextDocumentEdit& document : edit.documents) {
        Json text_document_edit = Json::object();

        Json target = Json::object();
        target.set("uri", Json::string(document.uri));
        text_document_edit.set("textDocument", std::move(target));

        Json edits = Json::array();
        for (const TextEdit& text_edit : document.edits) {
            Json entry = Json::object();
            entry.set("range", range_json(text_edit.range));
            entry.set("newText", Json::string(text_edit.new_text));
            edits.push(std::move(entry));
        }
        text_document_edit.set("edits", std::move(edits));
        changes.push(std::move(text_document_edit));
    }

    Json result = Json::object();
    result.set("documentChanges", std::move(changes));
    return result;
}

}
