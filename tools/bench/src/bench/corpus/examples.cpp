#include "bench/corpus/examples.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "check.hpp"
#include "check/check.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "lower/lower.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "source_map.hpp"
#include "verify/verify.hpp"

namespace mosaic::bench {

std::vector<SourceText> load_examples(const std::filesystem::path& directory) {
    std::vector<std::filesystem::path> paths;
    std::error_code error;

    for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end;
         it.increment(error)) {
        if (it->path().extension() == ".mos") {
            paths.push_back(it->path());
        }
    }
    std::ranges::sort(paths);

    std::vector<SourceText> sources;
    for (const std::filesystem::path& path : paths) {
        std::ifstream stream(path, std::ios::binary);
        if (!stream) {
            continue;
        }

        sources.push_back(
            SourceText{
                .path = path.filename().string(),
                .text = std::string(
                    std::istreambuf_iterator<char>(stream),
                    std::istreambuf_iterator<char>()
                ),
            }
        );
    }
    return sources;
}

namespace {

bool coexists_with_copy(const SourceText& source) {
    base::SourceMap sources;
    base::Diagnostics diagnostics;
    base::Interner interner;

    const auto first = sources.add(source.path, source.text);
    const auto second =
        sources.add(source.path + "_copy", with_module_suffix(source.text, "_copy"));
    if (!first || !second) {
        return false;
    }

    const front::Ast one = front::parse(*first, sources.file(*first).text(), interner, diagnostics);
    const front::Ast two =
        front::parse(*second, sources.file(*second).text(), interner, diagnostics);
    if (diagnostics.has_errors()) {
        return false;
    }

    const std::vector<sema::Unit> units{
        sema::Unit{.file = *first, .ast = &one},
        sema::Unit{.file = *second, .ast = &two},
    };
    static_cast<void>(sema::resolve_package(units, sources, interner, diagnostics));
    return !diagnostics.has_errors();
}

}

bool compiles_cleanly(const SourceText& source) {
    base::SourceMap sources;
    base::Diagnostics diagnostics;
    base::Interner interner;

    const auto added = sources.add(source.path, source.text);
    if (!added) {
        return false;
    }

    const front::Ast ast = front::parse(*added, sources.file(*added).text(), interner, diagnostics);
    if (diagnostics.has_errors()) {
        return false;
    }

    const std::vector<sema::Unit> units{sema::Unit{.file = *added, .ast = &ast}};
    const sema::Resolved resolved = sema::resolve_package(units, sources, interner, diagnostics);
    if (diagnostics.has_errors()) {
        return false;
    }

    const sema::Typed typed = sema::check_package(resolved, interner, diagnostics);
    if (diagnostics.has_errors()) {
        return false;
    }

    const mir::Mir lowered = mir::lower_package(resolved, typed, interner, diagnostics, sources);
    const mir::Env env{.package = resolved.package, .typed = typed, .interner = interner};
    if (diagnostics.has_errors() || !mir::verify(lowered, env).empty()) {
        return false;
    }

    static_cast<void>(own::check(lowered, env, diagnostics, own::Options{}));
    return !diagnostics.has_errors() && coexists_with_copy(source);
}

std::string with_module_suffix(std::string_view text, std::string_view suffix) {
    constexpr std::string_view keyword = "module ";

    const std::size_t at = text.find(keyword);
    if (at == std::string_view::npos) {
        return std::string(text);
    }

    const std::size_t end = text.find(';', at);
    if (end == std::string_view::npos) {
        return std::string(text);
    }

    std::string result(text.substr(0, end));
    result += suffix;
    result += text.substr(end);
    return result;
}

}
