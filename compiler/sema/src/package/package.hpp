#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "ast/ast.hpp"
#include "def/builtin.hpp"
#include "def/def.hpp"
#include "diagnostics.hpp"
#include "ids.hpp"
#include "interner.hpp"
#include "module/imports.hpp"
#include "module/module.hpp"
#include "resolve/resolution.hpp"
#include "source_map.hpp"
#include "symbols/members.hpp"

namespace mosaic::sema {

struct Unit {
    base::FileId file;
    const front::Ast* ast = nullptr;
};

struct Names {
    base::Symbol it;
    base::Symbol self_type;
    base::Symbol self_value;
    base::Symbol fn_bound;
    base::Symbol fn_once_bound;
};

enum class MemberStatus : std::uint8_t {
    Found,
    Missing,
    Private,
    Opaque,
};

struct MemberLookup {
    MemberStatus status = MemberStatus::Opaque;
    Resolution resolution;
};

class Package {
  public:
    std::vector<Unit> units;
    DefTable defs;
    ModuleTable modules;
    BuiltinTable builtins;
    MemberTable members;
    Names names;
    std::vector<ModuleId> unit_modules;
    std::vector<ImportTable> unit_imports;
    std::vector<std::vector<DefId>> item_defs;

    [[nodiscard]] const front::Ast& ast(std::uint32_t unit) const {
        return *units[unit].ast;
    }

    [[nodiscard]] DefId item_def(std::uint32_t unit, front::ItemId item) const {
        return item_defs[unit][item.value];
    }

    [[nodiscard]] Resolution find_global(std::uint32_t unit, base::Symbol name) const;

    [[nodiscard]] MemberLookup
    find_member(const Resolution& base, base::Symbol name, ModuleId from) const;

    [[nodiscard]] DefId find_type_def(std::uint32_t unit, front::TypeId type) const;

    void member_names(const Resolution& base, std::vector<base::Symbol>& out) const;

    [[nodiscard]] base::Symbol name_of(const Resolution& resolution) const;
};

[[nodiscard]] bool is_path_like(const Package& package, const Resolution& resolution);

}
