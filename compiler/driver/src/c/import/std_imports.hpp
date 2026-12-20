#pragma once

#include <string>
#include <vector>

#include "ast/ast.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "source_map.hpp"

namespace mosaic::driver {

struct CImportUnit {
    std::string name;
    std::vector<std::string> include_dirs;
    std::vector<std::string> defines;
    std::vector<std::string> flags;
    std::vector<std::string> link_flags;
    std::string standard = "c11";
    std::vector<std::string> sources;
};

struct CInterpWrapper {
    std::string module;
    std::string name;
    std::string symbol;
    std::string code;
};

struct CImportUse {
    std::string header;
    std::string resolved;
    std::string module;
};

struct SourceSet {
    std::vector<base::FileId> files;
    std::vector<front::Ast> asts;
    std::vector<std::string> includes;
    std::vector<std::string> include_dirs;
    std::vector<std::string> defines;
    std::string c_accessor_decls;
    std::string c_accessors;
    std::vector<CInterpWrapper> c_interp_wrappers;
    std::string standard = "c11";
    std::string profile = "std";
    std::string edition = "2026";
    std::string target;
    std::string sysroot;
    std::vector<CImportUnit> c_units;
    std::vector<CImportUse> c_imports;
};

void load_std_imports(
    SourceSet& set,
    base::SourceMap& sources,
    base::Interner& interner,
    base::Diagnostics& diagnostics
);

}
