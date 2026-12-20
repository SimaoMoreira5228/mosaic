#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "lsp/protocol/position.hpp"
#include "run/pipeline.hpp"

namespace mosaic::lsp {

struct Hover {
    std::string code;
    std::string doc;
    Range range;
};

struct Definition {
    std::string uri;
    Range range;
};

[[nodiscard]] std::optional<Hover>
hover(driver::Compilation& compilation, std::string_view document_uri, Position position);

[[nodiscard]] std::optional<Definition> definition(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position
);

}
