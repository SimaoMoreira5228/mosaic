#pragma once

#include <string>
#include <vector>

#include "ast/ast.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "source_map.hpp"

namespace mosaic::driver {

struct SourceSet {
    std::vector<base::FileId> files;
    std::vector<front::Ast> asts;
    std::vector<std::string> includes;
    std::vector<std::string> include_dirs;
    std::vector<std::string> defines;
    std::string standard = "c11";
};

void load_std_imports(
    SourceSet& set,
    base::SourceMap& sources,
    base::Interner& interner,
    base::Diagnostics& diagnostics
);

}
