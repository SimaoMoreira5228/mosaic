#pragma once

#include <string>
#include <string_view>

namespace mosaic::lsp {

std::string uri_to_path(std::string_view uri);

std::string path_to_uri(std::string_view path);

}
