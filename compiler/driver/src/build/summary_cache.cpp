#include "build/summary_cache.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <iterator>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ast/ast.hpp"
#include "ast/codec.hpp"
#include "build/module_store.hpp"
#include "build/module_summary.hpp"
#include "expand.hpp"
#include "run/pipeline.hpp"

namespace mosaic::driver {

namespace {

void sort_unique_meta_inputs(std::vector<MetaCacheInput>& inputs) {
    std::ranges::sort(inputs, [](const MetaCacheInput& left, const MetaCacheInput& right) {
        if (left.path != right.path) {
            return left.path < right.path;
        }
        if (left.start != right.start) {
            return left.start < right.start;
        }
        if (left.end != right.end) {
            return left.end < right.end;
        }
        return left.hash < right.hash;
    });
    inputs.erase(
        std::unique(
            inputs.begin(),
            inputs.end(),
            [](const MetaCacheInput& left, const MetaCacheInput& right) {
                return left.path == right.path && left.start == right.start &&
                    left.end == right.end && left.hash == right.hash;
            }
        ),
        inputs.end()
    );
}

} // namespace

std::string generator_environment_hash(const Compilation& compilation) {
    std::vector<std::string> entries;
    entries.emplace_back("meta-api 1");
    for (std::size_t unit = 0; unit < compilation.set.asts.size(); ++unit) {
        const front::Ast& ast = compilation.set.asts[unit];
        const base::SourceFile& source = compilation.sources.file(compilation.set.files[unit]);
        for (const front::Item& item : ast.items.storage()) {
            const auto* fn = std::get_if<front::FnItem>(&item.data);
            if (fn == nullptr || !fn->is_generator) {
                continue;
            }
            entries.push_back(
                std::format(
                    "{}\n{}\n{}",
                    source.path(),
                    compilation.interner.resolve(fn->name),
                    source.slice(item.span)
                )
            );
        }
    }
    std::ranges::sort(entries);
    std::string material;
    for (const std::string& entry : entries) {
        material += entry;
        material += "\n--\n";
    }
    return hash_source_text(material);
}

void restore_cached_expansions(
    Compilation& compilation,
    std::string_view environment_hash,
    std::vector<std::uint8_t>& preexpanded
) {
    if (compilation.force_meta_expansion) {
        return;
    }
    std::unordered_map<std::string, base::FileId> files;
    files.reserve(compilation.set.files.size());
    for (const base::FileId file : compilation.set.files) {
        files.emplace(std::string(compilation.sources.file(file).path()), file);
    }

    const std::size_t count =
        std::min(compilation.initial_summaries.size(), compilation.set.asts.size());
    for (std::size_t unit = 0; unit < count; ++unit) {
        ModuleSummary& summary = compilation.initial_summaries[unit];
        if (!summary.from_cache || summary.expanded_ast_bytes.empty() ||
            summary.meta_inputs.empty() || summary.meta_environment_hash != environment_hash) {
            continue;
        }

        bool valid = true;
        for (const MetaCacheInput& input : summary.meta_inputs) {
            const auto found = files.find(input.path);
            if (found == files.end()) {
                valid = false;
                break;
            }
            const std::string_view text = compilation.sources.file(found->second).text();
            if (input.start > input.end || input.end > text.size()) {
                valid = false;
                break;
            }
            if (hash_source_text(text.substr(input.start, input.end - input.start)) != input.hash) {
                valid = false;
                break;
            }
        }
        if (!valid) {
            continue;
        }

        front::Ast restored;
        if (!front::decode_ast(summary.expanded_ast_bytes, compilation.interner, restored)) {
            summary.expanded_ast_bytes.clear();
            summary.meta_inputs.clear();
            summary.meta_environment_hash.clear();
            continue;
        }
        compilation.set.asts[unit] = std::move(restored);
        preexpanded[unit] = 1;
        ++compilation.summary_stats.meta_reused;
    }
}

std::vector<MetaCacheInput> collect_meta_inputs(
    const Compilation& compilation,
    const mosaic::meta::MetaDependency& dependency
) {
    std::vector<MetaCacheInput> inputs;
    for (const mosaic::meta::DependencyInput& input : dependency.inputs) {
        if (input.unit >= compilation.resolved.package.units.size()) {
            continue;
        }
        const base::FileId file = compilation.resolved.package.units[input.unit].file;
        if (file.value >= compilation.sources.size()) {
            continue;
        }
        const base::SourceFile& source = compilation.sources.file(file);
        const std::string_view text = source.text();
        if (input.span.start > input.span.end || input.span.end > text.size()) {
            continue;
        }
        const std::string_view slice =
            text.substr(input.span.start, input.span.end - input.span.start);
        if (slice.empty()) {
            continue;
        }
        inputs.push_back(
            MetaCacheInput{
                .path = std::string(source.path()),
                .start = input.span.start,
                .end = input.span.end,
                .hash = hash_source_text(slice),
            }
        );
    }
    return inputs;
}

void refresh_and_save_summaries(
    Compilation& compilation,
    std::span<const std::vector<std::string>> meta_dependencies,
    std::span<const std::vector<MetaCacheInput>> meta_inputs,
    std::span<const std::uint8_t> meta_modified,
    std::span<const std::uint8_t> preexpanded,
    const std::string& meta_environment_hash,
    bool meta_ran
) {
    const std::size_t count = compilation.initial_summaries.size();
    compilation.module_summaries.clear();
    compilation.module_summaries.reserve(compilation.set.asts.size());

    std::optional<ModuleSummaryStore> store = ModuleSummaryStore::open();
    for (std::size_t unit = 0; unit < compilation.set.asts.size(); ++unit) {
        const bool preserved = unit < preexpanded.size() && preexpanded[unit] != 0;
        if (unit >= count) {
            const std::span<const std::string> unit_meta = unit < meta_dependencies.size()
                ? std::span<const std::string>(meta_dependencies[unit])
                : std::span<const std::string>{};
            const base::FileId file = compilation.set.files[unit];
            const std::string path(compilation.sources.file(file).path());
            const std::string text(compilation.sources.file(file).text());
            ModuleSummary summary = summarize_module(
                compilation.summary_context,
                path,
                text,
                compilation.set.asts[unit],
                compilation.interner,
                unit_meta
            );
            if (unit < meta_modified.size() && meta_modified[unit] && !preserved) {
                summary.meta_inputs =
                    unit < meta_inputs.size() ? meta_inputs[unit] : std::vector<MetaCacheInput>{};
                sort_unique_meta_inputs(summary.meta_inputs);
                summary.meta_environment_hash = meta_environment_hash;
                summary.expanded_ast_bytes =
                    front::encode_ast(compilation.set.asts[unit], compilation.interner);
            }
            compilation.module_summaries.push_back(std::move(summary));
            continue;
        }

        ModuleSummary summary = std::move(compilation.initial_summaries[unit]);
        const base::FileId file = compilation.set.files[unit];
        const std::string path(compilation.sources.file(file).path());
        const std::string text(compilation.sources.file(file).text());
        const front::Ast& ast = compilation.set.asts[unit];

        std::vector<std::string> preserved_meta;
        if (preserved) {
            preserved_meta = summary.meta_dependencies;
        }
        const std::span<const std::string> unit_meta = preserved
            ? std::span<const std::string>(preserved_meta)
            : (unit < meta_dependencies.size()
                   ? std::span<const std::string>(meta_dependencies[unit])
                   : std::span<const std::string>{});

        std::string next_expanded;
        std::vector<MetaCacheInput> next_inputs;
        std::string next_environment;
        if (!preserved && unit < meta_modified.size() && meta_modified[unit]) {
            next_expanded = front::encode_ast(ast, compilation.interner);
            next_inputs =
                unit < meta_inputs.size() ? meta_inputs[unit] : std::vector<MetaCacheInput>{};
            sort_unique_meta_inputs(next_inputs);
            next_environment = meta_environment_hash;
        }

        bool has_c_import = false;
        for (const front::Import& import : ast.imports[ast.module.imports]) {
            if (import.is_c) {
                has_c_import = true;
                break;
            }
        }
        bool changed = false;
        if (has_c_import || meta_ran || summary.source_hash != hash_source_text(text)) {
            changed = refresh_module_summary(
                compilation.summary_context,
                summary,
                path,
                text,
                ast,
                compilation.interner,
                unit_meta
            );
            if (summary.source_hash == hash_source_text(text)) {
                changed = changed || has_c_import || meta_ran;
            } else {
                changed = true;
            }
        }
        if (!preserved) {
            changed = changed || summary.expanded_ast_bytes != next_expanded ||
                summary.meta_inputs != next_inputs ||
                summary.meta_environment_hash != next_environment;
            summary.expanded_ast_bytes = std::move(next_expanded);
            summary.meta_inputs = std::move(next_inputs);
            summary.meta_environment_hash = std::move(next_environment);
        }
        if (summary.ast_bytes.empty()) {
            summary.ast_bytes = front::encode_ast(ast, compilation.interner);
            changed = true;
        }
        const bool was_cached = summary.from_cache;
        if (store && compilation.initial_parse_clean[unit] && (!was_cached || changed)) {
            if (store->save(compilation.summary_context, summary, path, text)) {
                ++compilation.summary_stats.saved;
            }
        }
        compilation.module_summaries.push_back(std::move(summary));
    }
}

} // namespace mosaic::driver
