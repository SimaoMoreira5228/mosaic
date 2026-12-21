#include "build/module_store.hpp"

#include <utility>

namespace mosaic::driver {

std::optional<ModuleSummaryStore> ModuleSummaryStore::open() {
    std::optional<DriverCache> cache = DriverCache::open();
    if (!cache) {
        return std::nullopt;
    }
    return ModuleSummaryStore(std::move(*cache));
}

std::optional<ModuleSummary> ModuleSummaryStore::load(
    const ModuleContext& context,
    std::string_view source_path,
    std::string_view source_text,
    bool& corrupt
) {
    corrupt = false;
    const std::string key = module_summary_key(context, source_path, source_text);
    const std::optional<std::string> stored = cache_.load_summary(key);
    if (!stored) {
        return std::nullopt;
    }

    std::optional<ModuleSummary> summary =
        deserialize_module_summary(*stored, context, source_path, source_text, corrupt);
    if (!summary || corrupt) {
        static_cast<void>(cache_.remove_summary(key));
        corrupt = true;
        return std::nullopt;
    }
    return summary;
}

bool ModuleSummaryStore::save(
    const ModuleContext& context,
    const ModuleSummary& summary,
    std::string_view source_path,
    std::string_view source_text
) {
    const std::string key = module_summary_key(context, source_path, source_text);
    return cache_.store_summary(key, serialize_module_summary(summary));
}

void ModuleSummaryStore::remove(
    const ModuleContext& context,
    std::string_view source_path,
    std::string_view source_text
) {
    const std::string key = module_summary_key(context, source_path, source_text);
    static_cast<void>(cache_.remove_summary(key));
}

}
