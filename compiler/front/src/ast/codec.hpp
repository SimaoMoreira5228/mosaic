#pragma once

#include <string>
#include <string_view>

#include "ast/ast.hpp"
#include "interner.hpp"

namespace mosaic::front {

[[nodiscard]] std::string encode_ast(const Ast& ast, const base::Interner& interner);

[[nodiscard]] bool decode_ast(std::string_view bytes, base::Interner& interner, Ast& out);

}
