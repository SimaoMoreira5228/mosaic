#pragma once

#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

#include "diagnostics.hpp"
#include "ids.hpp"
#include "interner.hpp"
#include "source_map.hpp"

namespace mosaic::sema {

struct Unit;

struct ModuleInfo {
    base::Symbol path;
    base::Symbol name;
    bool reloadable = false;
    bool permissive = false;
    std::unordered_map<base::Symbol, DefId> items;
    std::vector<ModuleId> re_exports;
};

class ModuleTable {
  public:
    ModuleId intern(base::Symbol path, base::Symbol name) {
        const auto found = by_path_.find(path);
        if (found != by_path_.end()) {
            return found->second;
        }

        const ModuleId id{static_cast<std::uint32_t>(modules_.size())};
        modules_.push_back(ModuleInfo{.path = path, .name = name, .items = {}, .re_exports = {}});
        by_path_.emplace(path, id);
        return id;
    }

    [[nodiscard]] ModuleId find(base::Symbol path) const {
        const auto found = by_path_.find(path);
        return found == by_path_.end() ? ModuleId{} : found->second;
    }

    [[nodiscard]] const ModuleInfo& operator[](ModuleId id) const {
        return modules_[id.value];
    }

    [[nodiscard]] ModuleInfo& operator[](ModuleId id) {
        return modules_[id.value];
    }

    [[nodiscard]] std::size_t size() const {
        return modules_.size();
    }

  private:
    std::vector<ModuleInfo> modules_;
    std::unordered_map<base::Symbol, ModuleId> by_path_;
};

[[nodiscard]] base::Symbol
join_path(std::span<const base::Symbol> segments, base::Interner& interner);

[[nodiscard]] std::vector<ModuleId> assign_modules(
    std::span<const Unit> units,
    const base::SourceMap& sources,
    base::Interner& interner,
    base::Diagnostics& diagnostics,
    ModuleTable& modules
);

}
