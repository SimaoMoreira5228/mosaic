#pragma once

#include <optional>
#include <string>

#include "build/cache.hpp"
#include "build/module_summary.hpp"

namespace mosaic::driver {

class ModuleSummaryStore {
  public:
    static std::optional<ModuleSummaryStore> open();

    [[nodiscard]] std::optional<ModuleSummary> load(
        const ModuleContext& context,
        std::string_view source_path,
        std::string_view source_text,
        bool& corrupt
    );

    bool save(
        const ModuleContext& context,
        const ModuleSummary& summary,
        std::string_view source_path,
        std::string_view source_text
    );

    void remove(
        const ModuleContext& context,
        std::string_view source_path,
        std::string_view source_text
    );

    [[nodiscard]] const DriverCache& cache() const {
        return cache_;
    }

  private:
    explicit ModuleSummaryStore(DriverCache cache) : cache_(std::move(cache)) {
    }

    DriverCache cache_;
};

}
