#include "contract.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace mosaic::c_contract {

namespace {

struct Block {
    Contract contract;
    std::string path;
    std::size_t order = 0;
};

struct SelectedFunction {
    FunctionContract function;
    Provenance provenance = Provenance::Inferred;
    std::string path;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
    std::uint32_t offset = 0;
    std::uint32_t length = 0;
};

Diagnostic make_diagnostic(
    Diagnostic::Severity severity,
    std::string code,
    std::string file,
    std::uint32_t line,
    std::uint32_t column,
    std::uint32_t offset,
    std::uint32_t length,
    std::string message
) {
    return Diagnostic{
        .severity = severity,
        .code = std::move(code),
        .file = std::move(file),
        .message = std::move(message),
        .line = line,
        .column = column,
        .offset = offset,
        .length = length,
    };
}

std::string metadata_key(const Contract& contract) {
    std::string out;
    auto add = [&](std::string_view value) {
        out += std::to_string(value.size());
        out += ':';
        out += value;
        out += ';';
    };
    add(contract.source);
    add(contract.version);
    add(contract.target);
    add(contract.reviewed_by);
    add(contract.evidence);
    return out;
}

void add_block_diagnostic(
    std::vector<Diagnostic>& diagnostics,
    Diagnostic::Severity severity,
    std::string_view code,
    const std::string& file,
    std::uint32_t line,
    std::uint32_t column,
    std::uint32_t offset,
    std::uint32_t length,
    std::string message
) {
    diagnostics.push_back(make_diagnostic(
        severity,
        std::string(code),
        file,
        line,
        column,
        offset,
        length,
        std::move(message)
    ));
}

void resolve_group(
    const std::string& name,
    const std::vector<Block>& blocks,
    std::vector<LoadedContract>& contracts,
    std::vector<Diagnostic>& diagnostics
) {
    bool has_reviewed = false;
    for (const Block& block : blocks) {
        if (block.contract.provenance == Provenance::Reviewed) {
            has_reviewed = true;
            break;
        }
    }
    const Provenance selected_provenance =
        has_reviewed ? Provenance::Reviewed : Provenance::Inferred;

    std::vector<const Block*> selected_blocks;
    for (const Block& block : blocks) {
        if (block.contract.provenance == selected_provenance) {
            selected_blocks.push_back(&block);
            continue;
        }
        for (const FunctionContract& function : block.contract.functions) {
            add_block_diagnostic(
                diagnostics,
                Diagnostic::Severity::Warning,
                "W-CONTRACT-PRECEDENCE",
                block.path,
                function.line,
                function.column,
                function.offset,
                function.length,
                std::format(
                    "inferred contract for `{}` in `{}` is ignored because a reviewed contract "
                    "takes precedence",
                    function.name,
                    name
                )
            );
        }
    }
    if (selected_blocks.empty()) {
        return;
    }

    const Block* metadata_source = selected_blocks.front();
    for (std::size_t index = 1; index < selected_blocks.size(); ++index) {
        const Block& candidate = *selected_blocks[index];
        if (metadata_key(candidate.contract) == metadata_key(metadata_source->contract)) {
            continue;
        }
        add_block_diagnostic(
            diagnostics,
            Diagnostic::Severity::Error,
            "E-CONTRACT-CONFLICT",
            candidate.path,
            candidate.contract.line,
            candidate.contract.column,
            candidate.contract.offset,
            candidate.contract.length,
            std::format(
                "conflicting metadata for contract `{}` (already defined in `{}`)",
                name,
                metadata_source->path
            )
        );
    }

    Contract merged = metadata_source->contract;
    merged.name = name;
    merged.provenance = selected_provenance;
    merged.functions.clear();
    merged.constants.clear();

    std::map<std::string, long long> constants;
    for (const Block* block : selected_blocks) {
        for (const Constant& constant : block->contract.constants) {
            const auto [found, inserted] = constants.emplace(constant.name, constant.value);
            if (inserted) {
                merged.constants.push_back(constant);
                continue;
            }
            if (found->second != constant.value) {
                add_block_diagnostic(
                    diagnostics,
                    Diagnostic::Severity::Error,
                    "E-CONTRACT-CONFLICT",
                    block->path,
                    constant.line,
                    constant.column,
                    constant.offset,
                    constant.length,
                    std::format(
                        "constant `{}` has conflicting values in contract `{}`",
                        constant.name,
                        name
                    )
                );
            }
        }
    }
    std::ranges::sort(merged.constants, [](const Constant& left, const Constant& right) {
        if (left.name != right.name) {
            return left.name < right.name;
        }
        return left.value < right.value;
    });

    std::map<std::string, SelectedFunction> functions;
    for (const Block* block : selected_blocks) {
        for (const FunctionContract& function : block->contract.functions) {
            const auto found = functions.find(function.name);
            if (found == functions.end()) {
                functions.emplace(
                    function.name,
                    SelectedFunction{
                        .function = function,
                        .provenance = block->contract.provenance,
                        .path = block->path,
                        .line = function.line,
                        .column = function.column,
                        .offset = function.offset,
                        .length = function.length,
                    }
                );
                continue;
            }
            SelectedFunction& existing = found->second;
            if (existing.function.canonical() == function.canonical()) {
                add_block_diagnostic(
                    diagnostics,
                    Diagnostic::Severity::Warning,
                    "W-CONTRACT-DUPLICATE",
                    block->path,
                    function.line,
                    function.column,
                    function.offset,
                    function.length,
                    std::format(
                        "duplicate contract for `{}` in `{}` is ignored (already defined in `{}`)",
                        function.name,
                        name,
                        existing.path
                    )
                );
                continue;
            }
            add_block_diagnostic(
                diagnostics,
                Diagnostic::Severity::Error,
                "E-CONTRACT-CONFLICT",
                block->path,
                function.line,
                function.column,
                function.offset,
                function.length,
                std::format(
                    "conflicting contract for `{}` in `{}` (already defined in `{}`)",
                    function.name,
                    name,
                    existing.path
                )
            );
        }
    }

    for (const auto& [function_name, selected] : functions) {
        static_cast<void>(function_name);
        merged.functions.push_back(selected.function);
    }
    const std::string hash = merged.hash();
    contracts.push_back(
        LoadedContract{
            .contract = std::move(merged),
            .path = metadata_source->path,
            .hash = hash,
        }
    );
}

}

ContractSet resolve_contracts(const std::vector<SourceText>& sources) {
    ContractSet set;
    std::vector<Block> blocks;
    std::size_t order = 0;
    for (const SourceText& source : sources) {
        std::vector<Contract> parsed =
            parse_contract_file(source.path, source.text, set.diagnostics);
        for (Contract& contract : parsed) {
            blocks.push_back(
                Block{
                    .contract = std::move(contract),
                    .path = source.path,
                    .order = order++,
                }
            );
        }
    }

    std::stable_sort(blocks.begin(), blocks.end(), [](const Block& left, const Block& right) {
        return left.order < right.order;
    });

    std::map<std::string, std::vector<const Block*>> groups;
    for (const Block& block : blocks) {
        groups[block.contract.name].push_back(&block);
    }
    for (const auto& [name, references] : groups) {
        std::vector<Block> copies;
        copies.reserve(references.size());
        for (const Block* reference : references) {
            copies.push_back(*reference);
        }
        resolve_group(name, copies, set.contracts, set.diagnostics);
    }

    std::ranges::sort(set.contracts, [](const LoadedContract& left, const LoadedContract& right) {
        return left.contract.name < right.contract.name;
    });

    std::map<std::string, std::pair<std::string, std::string>> owners;
    for (const LoadedContract& loaded : set.contracts) {
        for (const FunctionContract& function : loaded.contract.functions) {
            const auto [found, inserted] = owners.emplace(
                function.name,
                std::pair{loaded.contract.name, function.canonical()}
            );
            if (inserted) {
                continue;
            }
            if (found->second.first == loaded.contract.name) {
                continue;
            }
            add_block_diagnostic(
                set.diagnostics,
                Diagnostic::Severity::Error,
                "E-CONTRACT-CONFLICT",
                loaded.path,
                function.line,
                function.column,
                function.offset,
                function.length,
                std::format(
                    "function `{}` is declared by both contract `{}` and contract `{}`",
                    function.name,
                    found->second.first,
                    loaded.contract.name
                )
            );
        }
    }

    std::ranges::stable_sort(set.diagnostics, [](const Diagnostic& left, const Diagnostic& right) {
        return std::tie(left.file, left.line, left.column, left.code, left.message) <
            std::tie(right.file, right.line, right.column, right.code, right.message);
    });
    return set;
}

ContractSet load_contract_files(const std::vector<std::string>& paths) {
    ContractSet set;
    std::vector<SourceText> sources;
    sources.reserve(paths.size());
    for (const std::string& path : paths) {
        std::ifstream stream(path, std::ios::binary);
        if (!stream) {
            add_block_diagnostic(
                set.diagnostics,
                Diagnostic::Severity::Error,
                "E-CONTRACT-READ",
                path,
                1,
                1,
                0,
                0,
                "cannot read contract file"
            );
            continue;
        }
        std::string text{
            std::istreambuf_iterator<char>(stream),
            std::istreambuf_iterator<char>(),
        };
        if (stream.bad()) {
            add_block_diagnostic(
                set.diagnostics,
                Diagnostic::Severity::Error,
                "E-CONTRACT-READ",
                path,
                1,
                1,
                0,
                0,
                "cannot read contract file"
            );
            continue;
        }
        sources.push_back(SourceText{.path = path, .text = std::move(text)});
    }
    ContractSet parsed = resolve_contracts(sources);
    set.diagnostics.insert(
        set.diagnostics.end(),
        std::make_move_iterator(parsed.diagnostics.begin()),
        std::make_move_iterator(parsed.diagnostics.end())
    );
    set.contracts = std::move(parsed.contracts);
    return set;
}

const FunctionContract*
find_function(const ContractSet& set, std::string_view name, const LoadedContract** owner) {
    for (const LoadedContract& loaded : set.contracts) {
        for (const FunctionContract& function : loaded.contract.functions) {
            if (function.name == name) {
                if (owner != nullptr) {
                    *owner = &loaded;
                }
                return &function;
            }
        }
    }
    return nullptr;
}

}
