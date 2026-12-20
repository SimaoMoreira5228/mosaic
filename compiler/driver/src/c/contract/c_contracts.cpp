#include "c/contract/c_contracts.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "contract.hpp"
#include "project/package/manifest.hpp"
#include "run/pipeline.hpp"

namespace mosaic::driver {

namespace {

bool is_regular(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}

void collect_mosc_files(const std::filesystem::path& root, std::vector<std::string>& out) {
    std::error_code error;
    if (!std::filesystem::is_directory(root, error)) {
        return;
    }
    for (auto iterator = std::filesystem::recursive_directory_iterator(
             root,
             std::filesystem::directory_options::skip_permission_denied,
             error
         );
         iterator != std::filesystem::recursive_directory_iterator();
         ++iterator) {
        if (iterator->is_directory(error)) {
            const std::string name = iterator->path().filename().string();
            if (name == ".git" || name == "build" || name == "target") {
                iterator.disable_recursion_pending();
            }
            continue;
        }
        if (iterator->is_regular_file(error) && iterator->path().extension() == ".mosc") {
            out.push_back(iterator->path().string());
        }
    }
}

std::string canonical_key(const std::string& path) {
    std::error_code error;
    const std::filesystem::path canonical =
        std::filesystem::weakly_canonical(std::filesystem::path(path), error);
    return (error ? std::filesystem::path(path) : canonical).string();
}

void add_path(std::vector<std::string>& paths, std::set<std::string>& seen, std::string path) {
    if (path.empty()) {
        return;
    }
    std::string key = canonical_key(path);
    if (!seen.insert(key).second) {
        return;
    }
    paths.push_back(std::move(key));
}

std::vector<std::string> discover_contract_paths(const Compilation& compilation) {
    std::vector<std::string> paths;
    std::set<std::string> seen;
    if (!compilation.contract_paths.empty()) {
        for (const std::string& path : compilation.contract_paths) {
            add_path(paths, seen, path);
        }
        return paths;
    }

    for (const std::string& input : compilation.input_paths) {
        const std::filesystem::path source(input);
        const std::filesystem::path parent =
            source.has_parent_path() ? source.parent_path() : std::filesystem::path(".");
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(parent, error)) {
            if (entry.is_regular_file(error) && entry.path().extension() == ".mosc") {
                add_path(paths, seen, entry.path().string());
            }
        }
        if (const auto manifest = find_project_manifest(parent)) {
            std::vector<std::string> tree;
            collect_mosc_files(manifest->parent_path(), tree);
            for (const std::string& path : tree) {
                add_path(paths, seen, path);
            }
        }
    }

    for (const CImportUse& use : compilation.set.c_imports) {
        if (use.resolved.empty()) {
            continue;
        }
        const std::filesystem::path resolved(use.resolved);
        std::filesystem::path sibling = resolved;
        sibling.replace_extension(".mosc");
        if (is_regular(sibling)) {
            add_path(paths, seen, sibling.string());
        }
        const std::filesystem::path appended(use.resolved + ".mosc");
        if (is_regular(appended)) {
            add_path(paths, seen, appended.string());
        }
    }

    std::ranges::sort(paths);
    return paths;
}

void emit_contract_diagnostics(
    Compilation& compilation,
    const std::map<std::string, base::FileId>& files,
    const std::vector<c_contract::Diagnostic>& diagnostics
) {
    for (const c_contract::Diagnostic& diagnostic : diagnostics) {
        const auto found = files.find(diagnostic.file);
        if (found == files.end()) {
            continue;
        }
        const base::SourceFile& file = compilation.sources.file(found->second);
        const std::size_t size = file.text().size();
        const std::size_t start = std::min<std::size_t>(diagnostic.offset, size);
        const std::size_t length = std::max<std::size_t>(diagnostic.length, 1);
        const std::size_t end = std::min(start + length, size);
        const base::Span span{
            .start = static_cast<std::uint32_t>(start),
            .end = static_cast<std::uint32_t>(end),
        };
        switch (diagnostic.severity) {
        case c_contract::Diagnostic::Severity::Error:
            compilation.diagnostics.error(diagnostic.code, found->second, span, diagnostic.message);
            break;
        case c_contract::Diagnostic::Severity::Warning:
            compilation.diagnostics
                .warning(diagnostic.code, found->second, span, diagnostic.message);
            break;
        case c_contract::Diagnostic::Severity::Note:
            compilation.diagnostics.note(diagnostic.code, found->second, span, diagnostic.message);
            break;
        }
    }
}

}

void load_c_contracts(Compilation& compilation) {
    const std::vector<std::string> paths = discover_contract_paths(compilation);
    if (paths.empty()) {
        return;
    }

    std::vector<c_contract::SourceText> texts;
    texts.reserve(paths.size());
    std::map<std::string, base::FileId> files;
    for (const std::string& path : paths) {
        std::string text;
        std::ifstream stream(path, std::ios::binary);
        if (!stream) {
            text.clear();
        } else {
            text.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
        }
        const auto added = compilation.sources.add(path, text);
        if (!added) {
            continue;
        }
        files.emplace(path, *added);
        if (stream && !stream.bad()) {
            texts.push_back(c_contract::SourceText{.path = path, .text = std::move(text)});
            continue;
        }
        const c_contract::Diagnostic missing{
            .severity = c_contract::Diagnostic::Severity::Error,
            .code = "E-CONTRACT-READ",
            .file = path,
            .message = "cannot read contract file",
            .line = 1,
            .column = 1,
            .offset = 0,
            .length = 0,
        };
        emit_contract_diagnostics(compilation, files, {missing});
    }

    c_contract::ContractSet set = c_contract::resolve_contracts(texts);
    emit_contract_diagnostics(compilation, files, set.diagnostics);
    compilation.contracts = std::move(set);
}

}
