#pragma once

#include <string>

#include "ast/ast.hpp"
#include "ast/ids.hpp"
#include "interner.hpp"

namespace mosaic::front {

[[nodiscard]] std::string dump(const Ast& ast, const base::Interner& interner);

[[nodiscard]] std::string dump_expr(const Ast& ast, const base::Interner& interner, ExprId id);

[[nodiscard]] std::string dump_type(const Ast& ast, const base::Interner& interner, TypeId id);

[[nodiscard]] std::string
dump_pattern(const Ast& ast, const base::Interner& interner, PatternId id);

}
