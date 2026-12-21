#include "run/pipeline.hpp"
#include "diagnostics/checkfree.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "ast/codec.hpp"
#include "build/module_store.hpp"
#include "c/contract/c_contracts.hpp"
#include "c/import/c_imports.hpp"
#include "check.hpp"
#include "check/check.hpp"
#include "diagnostics/diagnostics_json.hpp"
#include "diagnostics/diagnostics_sarif.hpp"
#include "expand.hpp"
#include "lower/lower.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "project/deps/resolve.hpp"
#include "project/package/digest.hpp"
#include "project/package/manifest.hpp"
#include "run.hpp"
#include "run/foreign.hpp"
#include "run/source_io.hpp"
#include "target.hpp"
#include "toolchain/paths.hpp"
#include "types/collect/collect.hpp"

namespace mosaic::driver {

std::vector<std::string> expand_paths(const std::vector<std::string>& paths) {
    std::vector<std::string> expanded;

    for (const std::string& path : paths) {
        std::error_code error;
        if (!std::filesystem::is_directory(path, error)) {
            expanded.push_back(path);
            continue;
        }

        std::vector<std::string> found;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(path, error)) {
            if (entry.is_regular_file() && entry.path().extension() == ".mos") {
                found.push_back(entry.path().string());
            }
        }

        std::ranges::sort(found);
        expanded.insert(expanded.end(), found.begin(), found.end());
    }
    return expanded;
}

std::optional<Project> current_project_or_report() {
    std::string error;
    std::optional<Project> project = mosaic::driver::current_project(error);
    if (!project) {
        std::cerr << "error: " << error << '\n';
    }
    return project;
}

namespace {

std::string canonical_path(std::string_view path) {
    std::error_code error;
    const std::filesystem::path canonical =
        std::filesystem::weakly_canonical(std::filesystem::path(std::string(path)), error);
    return error ? std::string(path) : canonical.string();
}

void add_parsed(Compilation& compilation, base::FileId file, const std::string& source_text) {
    compilation.input_paths.push_back(std::string(compilation.sources.file(file).path()));
    compilation.set.files.push_back(file);
    const std::string& path = std::string(compilation.sources.file(file).path());

    std::optional<ModuleSummary> loaded;
    if (std::optional<ModuleSummaryStore> store = ModuleSummaryStore::open()) {
        bool corrupt = false;
        loaded = store->load(compilation.summary_context, path, source_text, corrupt);
        if (corrupt) {
            ++compilation.summary_stats.corrupt;
        }
        if (loaded) {
            front::Ast ast;
            if (front::decode_ast(loaded->ast_bytes, compilation.interner, ast)) {
                compilation.set.asts.push_back(std::move(ast));
                compilation.initial_summaries.push_back(std::move(*loaded));
                compilation.initial_parse_clean.push_back(true);
                ++compilation.summary_stats.loaded;
                return;
            }
            ++compilation.summary_stats.corrupt;
            store->remove(compilation.summary_context, path, source_text);
        }
    }

    const std::size_t errors_before = compilation.diagnostics.error_count();
    front::Ast parsed =
        front::parse(file, source_text, compilation.interner, compilation.diagnostics);
    compilation.initial_parse_clean.push_back(
        compilation.diagnostics.error_count() == errors_before
    );
    compilation.initial_summaries.push_back(summarize_module(
        compilation.summary_context,
        path,
        source_text,
        parsed,
        compilation.interner
    ));
    compilation.set.asts.push_back(std::move(parsed));
    ++compilation.summary_stats.parsed;
}

std::string manifest_text_hash(const std::filesystem::path& path) {
    std::string contents;
    if (!read_file(path.string(), contents)) {
        return "unavailable";
    }
    return hash_source_text(contents);
}

void establish_summary_context(
    Compilation& compilation,
    const std::filesystem::path& manifest_path,
    const std::string& fallback_root
) {
    std::string manifest_hash = "none";
    std::string contracts_root = fallback_root;
    if (!manifest_path.empty()) {
        manifest_hash = manifest_text_hash(manifest_path);
        contracts_root = manifest_path.parent_path().string();
    }
    compilation.summary_context =
        make_module_context(compilation, manifest_hash, contract_fingerprint(contracts_root));
}

void refresh_and_save_summaries(
    Compilation& compilation,
    std::span<const std::vector<std::string>> meta_dependencies,
    bool meta_ran
) {
    const std::size_t count = compilation.initial_summaries.size();
    compilation.module_summaries.clear();
    compilation.module_summaries.reserve(compilation.set.asts.size());

    std::optional<ModuleSummaryStore> store = ModuleSummaryStore::open();
    for (std::size_t unit = 0; unit < compilation.set.asts.size(); ++unit) {
        const std::span<const std::string> unit_meta = unit < meta_dependencies.size()
            ? std::span<const std::string>(meta_dependencies[unit])
            : std::span<const std::string>{};
        if (unit >= count) {
            const base::FileId file = compilation.set.files[unit];
            const std::string path(compilation.sources.file(file).path());
            const std::string& text = std::string(compilation.sources.file(file).text());
            compilation.module_summaries.push_back(summarize_module(
                compilation.summary_context,
                path,
                text,
                compilation.set.asts[unit],
                compilation.interner,
                unit_meta
            ));
            continue;
        }

        ModuleSummary summary = std::move(compilation.initial_summaries[unit]);
        const base::FileId file = compilation.set.files[unit];
        const std::string path(compilation.sources.file(file).path());
        const std::string text = std::string(compilation.sources.file(file).text());
        const front::Ast& ast = compilation.set.asts[unit];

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

void check_profile(Compilation& compilation) {
    const auto rank = [](std::string_view profile) {
        if (profile == "core") {
            return 0;
        }
        if (profile == "alloc") {
            return 1;
        }
        return 2;
    };

    const int allowed = rank(compilation.set.profile);
    for (std::size_t unit = 0; unit < compilation.set.asts.size(); ++unit) {
        const front::Ast& ast = compilation.set.asts[unit];
        for (const front::Import& import : ast.imports[ast.module.imports]) {
            if (import.is_c || import.path.count == 0) {
                continue;
            }

            std::string path;
            for (const base::Symbol segment : ast.symbol_lists[import.path]) {
                if (!path.empty()) {
                    path += '.';
                }
                path += compilation.interner.resolve(segment);
            }
            if (!path.starts_with("std.")) {
                continue;
            }

            const std::string_view module(path);
            const int required = module.starts_with("std.core.") || module == "std.meta" ||
                    module.starts_with("std.meta.")
                ? 0
                : module.starts_with("std.alloc.") ? 1
                                                   : 2;
            if (required <= allowed) {
                continue;
            }

            compilation.diagnostics.error(
                "E-BUILD-PROFILE",
                compilation.set.files[unit],
                import.span,
                std::format(
                    "package profile `{}` cannot import `{}`; raise the profile",
                    compilation.set.profile,
                    path
                )
            );
        }
    }
}

bool needs_meta_expansion(const SourceSet& set) {
    for (const front::Ast& ast : set.asts) {
        for (const front::Item& item : ast.items.storage()) {
            if (const auto* fn = std::get_if<front::FnItem>(&item.data)) {
                if (fn->is_generator) {
                    return true;
                }
            }
            if (const auto* decl = std::get_if<front::StructItem>(&item.data)) {
                if (decl->is_attribute) {
                    return true;
                }
            }
            for (const front::Attr& attr : ast.attrs[item.attrs]) {
                if (!front::unqualified_attr(ast, attr)) {
                    return true;
                }
            }
        }
    }
    return false;
}

void finish_analysis(Compilation& compilation) {
    const auto parsed_target = base::Target::parse(compilation.target);
    const std::string normalized_target =
        parsed_target ? parsed_target->clang_triple() : compilation.target;
    compilation.set.target = normalized_target;
    compilation.sysroot = resolve_sysroot(compilation.target, compilation.sysroot);
    compilation.set.sysroot = compilation.sysroot;

    if (compilation.diagnostics.has_errors()) {
        return;
    }

    load_std_imports(
        compilation.set,
        compilation.sources,
        compilation.interner,
        compilation.diagnostics
    );
    if (compilation.diagnostics.has_errors()) {
        return;
    }

    load_c_imports(
        compilation.set,
        compilation.sources,
        compilation.interner,
        compilation.diagnostics
    );
    if (compilation.diagnostics.has_errors()) {
        return;
    }

    load_c_contracts(compilation);
    if (compilation.diagnostics.has_errors()) {
        return;
    }

    check_profile(compilation);
    if (compilation.diagnostics.has_errors()) {
        return;
    }

    std::vector<sema::Unit> units;
    units.reserve(compilation.set.asts.size());
    for (std::size_t i = 0; i < compilation.set.asts.size(); ++i) {
        units.push_back(
            sema::Unit{.file = compilation.set.files[i], .ast = &compilation.set.asts[i]}
        );
    }

    compilation.resolved = sema::resolve_package(
        units,
        compilation.sources,
        compilation.interner,
        compilation.diagnostics
    );
    if (compilation.diagnostics.has_errors()) {
        return;
    }

    std::vector<std::vector<std::string>> meta_dependencies;
    bool meta_ran = false;
    if (needs_meta_expansion(compilation.set)) {
        sema::Typed meta_types;
        base::Diagnostics meta_diagnostics;
        sema::collect_types(
            compilation.resolved,
            compilation.interner,
            meta_diagnostics,
            meta_types
        );
        if (!meta_diagnostics.has_errors()) {
            const mosaic::meta::ExpansionResult expansion = mosaic::meta::expand(
                compilation.set.asts,
                compilation.set.files,
                compilation.resolved,
                meta_types,
                compilation.sources,
                compilation.interner,
                compilation.diagnostics
            );
            if (compilation.diagnostics.has_errors()) {
                return;
            }
            meta_ran = expansion.changed || !expansion.dependencies.empty();
            meta_dependencies.resize(compilation.set.asts.size());
            for (const mosaic::meta::MetaDependency& dependency : expansion.dependencies) {
                if (dependency.unit >= meta_dependencies.size()) {
                    continue;
                }
                meta_dependencies[dependency.unit].push_back(hash_source_text(dependency.material));
            }
            compilation.expansions.clear();
            for (const mosaic::meta::GeneratedDeclaration& generated : expansion.declarations) {
                ExpandedDeclaration record{
                    .target = generated.target_name,
                    .generator = generated.generator_name,
                    .generator_file = std::nullopt,
                    .generator_span = generated.generator_span,
                    .generator_path = {},
                    .generator_line = 0,
                    .generator_column = 0,
                    .application_file = std::nullopt,
                    .application_span = generated.application_span,
                    .application_path = {},
                    .application_line = 0,
                    .application_column = 0,
                    .text = generated.text,
                };
                const auto locate = [&](std::uint32_t unit,
                                        base::Span span,
                                        std::optional<base::FileId>& out_file,
                                        std::string& path,
                                        std::uint32_t& line,
                                        std::uint32_t& column) {
                    if (unit >= compilation.resolved.package.units.size()) {
                        return;
                    }
                    const base::FileId file = compilation.resolved.package.units[unit].file;
                    if (file.value >= compilation.sources.size()) {
                        return;
                    }
                    const base::SourceFile& source = compilation.sources.file(file);
                    const base::LineColumn where = source.line_column(span.start);
                    out_file = file;
                    path = std::string(source.path());
                    line = where.line;
                    column = where.byte_column;
                };
                locate(
                    generated.generator_unit,
                    generated.generator_span,
                    record.generator_file,
                    record.generator_path,
                    record.generator_line,
                    record.generator_column
                );
                locate(
                    generated.application_unit,
                    generated.application_span,
                    record.application_file,
                    record.application_path,
                    record.application_line,
                    record.application_column
                );
                compilation.expansions.push_back(std::move(record));
            }
            if (expansion.changed) {
                units.clear();
                units.reserve(compilation.set.asts.size());
                for (std::size_t i = 0; i < compilation.set.asts.size(); ++i) {
                    units.push_back(
                        sema::Unit{
                            .file = compilation.set.files[i],
                            .ast = &compilation.set.asts[i],
                        }
                    );
                }
                compilation.resolved = sema::resolve_package(
                    units,
                    compilation.sources,
                    compilation.interner,
                    compilation.diagnostics
                );
                if (compilation.diagnostics.has_errors()) {
                    return;
                }
            }
        }
    }

    const bool aggregate_abi_conformant = compilation.set.target.empty() ||
        compilation.set.target == base::Target::host().clang_triple();
    compilation.typed = sema::check_package(
        compilation.resolved,
        compilation.interner,
        compilation.diagnostics,
        compilation.jobs,
        aggregate_abi_conformant
    );

    const std::size_t diagnostic_count = compilation.diagnostics.all().size();
    for (std::size_t index = 0; index < diagnostic_count; ++index) {
        const base::Diagnostic diagnostic = compilation.diagnostics.all()[index];
        for (const ExpandedDeclaration& declaration : compilation.expansions) {
            if (declaration.application_file.has_value() &&
                diagnostic.file == *declaration.application_file &&
                diagnostic.span.start == declaration.application_span.start &&
                declaration.generator_file.has_value()) {
                compilation.diagnostics.note(
                    "E-META-GEN",
                    *declaration.generator_file,
                    declaration.generator_span,
                    std::format("generated by `{}`", declaration.generator)
                );
                break;
            }
        }
    }

    refresh_and_save_summaries(compilation, meta_dependencies, meta_ran);
}

}

bool analyze(Compilation& compilation, const std::vector<std::string>& paths) {
    std::filesystem::path manifest_path;
    if (!paths.empty()) {
        std::string error;
        const std::optional<std::filesystem::path> manifest = find_project_manifest(paths.front());
        if (manifest) {
            manifest_path = *manifest;
            const std::optional<Manifest> loaded = load_manifest(*manifest, error);
            if (loaded) {
                compilation.set.profile = loaded->profile;
                compilation.set.edition = loaded->edition;
            }
        }
    }

    establish_summary_context(
        compilation,
        manifest_path,
        paths.empty() ? std::string{} : std::filesystem::path(paths.front()).parent_path().string()
    );

    for (const std::string& path : paths) {
        std::string text;
        if (!read_file(path, text)) {
            return false;
        }
        const auto added = compilation.sources.add(path, text);
        if (!added) {
            return false;
        }

        add_parsed(compilation, *added, text);
    }

    finish_analysis(compilation);
    return true;
}

bool analyze_text(Compilation& compilation, std::string path, std::string text) {
    establish_summary_context(compilation, {}, std::filesystem::path(path).parent_path().string());
    const std::string source_text = text;
    const auto added = compilation.sources.add(std::move(path), std::move(text));
    if (!added) {
        return false;
    }

    add_parsed(compilation, *added, source_text);
    finish_analysis(compilation);
    return true;
}

ProjectCheck analyze_project(
    Compilation& compilation,
    const std::string& document_path,
    const std::vector<SourceOverride>& overrides
) {
    const std::optional<std::filesystem::path> manifest =
        find_project_manifest(std::filesystem::path(document_path));
    if (!manifest) {
        return ProjectCheck{.status = ProjectStatus::NoProject, .error = {}};
    }

    std::string error;
    if (const std::optional<Manifest> loaded = load_manifest(*manifest, error)) {
        compilation.set.profile = loaded->profile;
        compilation.set.edition = loaded->edition;
    }
    const std::optional<Project> project = resolve_manifest(*manifest, error);
    if (!project) {
        return ProjectCheck{.status = ProjectStatus::Failed, .error = std::move(error)};
    }
    establish_summary_context(compilation, *manifest, project->root.string());

    std::unordered_map<std::string, const SourceOverride*> by_path;
    by_path.reserve(overrides.size());
    for (const SourceOverride& override : overrides) {
        by_path[canonical_path(override.path)] = &override;
    }

    std::unordered_set<std::string> loaded;
    loaded.reserve(project->sources.size());
    for (const std::string& source : project->sources) {
        const std::string key = canonical_path(source);
        loaded.insert(key);

        std::string text;
        const auto override = by_path.find(key);
        if (override != by_path.end()) {
            text = override->second->text;
        } else if (!read_file(source, text)) {
            return ProjectCheck{
                .status = ProjectStatus::Failed,
                .error = "cannot read " + source,
            };
        }

        const std::string copy = text;
        const auto added = compilation.sources.add(source, std::move(text));
        if (!added) {
            return ProjectCheck{
                .status = ProjectStatus::Failed,
                .error = "cannot load " + source,
            };
        }
        add_parsed(compilation, *added, copy);
    }

    for (const SourceOverride& override : overrides) {
        if (loaded.contains(canonical_path(override.path))) {
            continue;
        }

        const auto added = compilation.sources.add(override.path, override.text);
        if (!added) {
            return ProjectCheck{
                .status = ProjectStatus::Failed,
                .error = "cannot load " + override.path,
            };
        }
        add_parsed(compilation, *added, override.text);
    }

    finish_analysis(compilation);
    return ProjectCheck{.status = ProjectStatus::Checked, .error = {}};
}

int run_program(Compilation& compilation, bool trace, bool paranoid) {
    if (compilation.diagnostics.has_errors()) {
        print_diagnostics(compilation);
        return exit_failure;
    }

    const mosaic::mir::Mir mir = mosaic::mir::lower_package(
        compilation.resolved,
        compilation.typed,
        compilation.interner,
        compilation.diagnostics,
        compilation.sources
    );

    const mosaic::mir::Env env{
        .package = compilation.resolved.package,
        .typed = compilation.typed,
        .interner = compilation.interner,
    };
    if (!compilation.diagnostics.has_errors()) {
        static_cast<void>(
            mosaic::own::check(mir, env, compilation.diagnostics, mosaic::own::Options{})
        );
    }

    mosaic::driver::enforce_checkfree(mir, env, compilation.diagnostics);
    print_diagnostics(compilation);
    if (compilation.diagnostics.has_errors()) {
        return exit_failure;
    }

    std::string foreign_error;
    std::unique_ptr<ForeignRuntime> foreign =
        prepare_foreign_calls(compilation, mir, foreign_error);
    if (!foreign && !foreign_error.empty()) {
        std::cerr << "error: " << foreign_error << '\n';
        return exit_failure;
    }

    const mosaic::interp::Options options{
        .trace = trace,
        .paranoid = paranoid,
        .foreign_calls = foreign ? foreign->calls().data() : nullptr,
        .foreign_call_count = foreign ? foreign->calls().size() : 0,
    };
    const mosaic::interp::Streams streams{.out = std::cout, .err = std::cerr};
    const mosaic::interp::Outcome outcome =
        mosaic::interp::run_main(mir, env, compilation.sources, options, streams);

    if (paranoid) {
        std::cerr << "paranoid: user_drops=" << outcome.user_drops << '\n';
    }
    return outcome.exit_code;
}

void check_ownership(Compilation& compilation) {
    if (compilation.diagnostics.has_errors()) {
        return;
    }

    const mosaic::mir::Mir mir = mosaic::mir::lower_package(
        compilation.resolved,
        compilation.typed,
        compilation.interner,
        compilation.diagnostics,
        compilation.sources
    );
    if (compilation.diagnostics.has_errors()) {
        return;
    }

    const mosaic::mir::Env env{
        .package = compilation.resolved.package,
        .typed = compilation.typed,
        .interner = compilation.interner,
    };
    static_cast<void>(
        mosaic::own::check(mir, env, compilation.diagnostics, mosaic::own::Options{})
    );
}

std::string analysis_summary_text(const Compilation& compilation) {
    std::string out;
    out += "modules: " + std::to_string(compilation.module_summaries.size()) + " total, " +
        std::to_string(compilation.summary_stats.loaded) + " cached, " +
        std::to_string(compilation.summary_stats.parsed) + " parsed, " +
        std::to_string(compilation.summary_stats.saved) + " saved";
    if (compilation.summary_stats.corrupt != 0) {
        out += ", " + std::to_string(compilation.summary_stats.corrupt) + " corrupt";
    }
    out += "\n";
    for (const ModuleSummary& summary : compilation.module_summaries) {
        out += "  " + summary.module_path + " interface=" + summary.interface_hash;
        if (summary.from_cache) {
            out += " cached";
        }
        out += "\n";
    }
    return out;
}

void print_diagnostics(const Compilation& compilation, DiagnosticFormat format) {
    if (format == DiagnosticFormat::Json) {
        std::cout << diagnostics_json(compilation.diagnostics, compilation.sources);
        return;
    }

    if (format == DiagnosticFormat::Sarif) {
        std::cout << diagnostics_sarif(compilation.diagnostics, compilation.sources);
        return;
    }

    for (const auto& diagnostic : compilation.diagnostics.all()) {
        std::cerr << base::render(diagnostic, compilation.sources);
    }
}

bool write_file(const std::string& path, const std::string& contents) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }

    stream << contents;
    return stream.good();
}

}
