#pragma once

#include <expected>
#include <memory>
#include <string>
#include <vector>

#include "ast/ast.hpp"
#include "bench/corpus/corpus.hpp"
#include "interner.hpp"
#include "ir/body.hpp"
#include "package/package.hpp"
#include "package/resolve.hpp"
#include "source_map.hpp"
#include "types/core/typed.hpp"

namespace mosaic::bench {

struct Staged {
    base::SourceMap sources;
    std::vector<base::FileId> ids;
    base::Interner interner;
    std::vector<front::Ast> asts;
    std::vector<sema::Unit> units;
    sema::Resolved resolved;
    sema::Typed typed;
    mir::Mir mir;
};

[[nodiscard]] std::expected<std::unique_ptr<Staged>, std::string> stage(const Corpus& corpus);

}
