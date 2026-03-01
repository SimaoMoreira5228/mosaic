#pragma once

#include <istream>
#include <ostream>
#include <string>
#include <string_view>

namespace mosaic::lsp {

bool read_frame(std::istream& input, std::string& body);

void write_frame(std::ostream& output, std::string_view body);

}
