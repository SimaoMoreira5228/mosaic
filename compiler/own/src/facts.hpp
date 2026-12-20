#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "ir/mir_ids.hpp"
#include "ir/place.hpp"
#include "types/core/type.hpp"

namespace mosaic::own {

using ViewStorageSummaries = std::unordered_map<std::uint32_t, bool>;

inline constexpr std::uint32_t none = ~std::uint32_t{0};

namespace place_state {

inline constexpr std::uint8_t uninitialized = 1;
inline constexpr std::uint8_t available = 2;
inline constexpr std::uint8_t moved = 4;
inline constexpr std::uint8_t consumed = 8;

}

namespace obligation_state {

inline constexpr std::uint8_t idle = 1;
inline constexpr std::uint8_t pending = 2;

}

enum class DropMode : std::uint8_t {
    Unreached,
    Always,
    Never,
    Dynamic,
};

struct PathNode {
    mir::LocalId local;
    std::uint32_t parent = none;
    mir::ProjectionKind kind = mir::ProjectionKind::Field;
    std::uint32_t value = 0;
    std::uint32_t end = 0;
    sema::TypeRef type;
    bool tracked = true;
    std::uint32_t first_child = none;
    std::uint32_t next_sibling = none;
};

struct Facts {
    std::vector<PathNode> paths;
    std::vector<std::uint32_t> root_of;
    std::vector<std::uint32_t> holder_of;
    std::vector<mir::LocalId> holders;
    std::vector<std::uint32_t> loan_of_statement;
    std::vector<std::uint32_t> loan_statement;
    std::uint32_t loan_words = 0;
    std::vector<std::uint8_t> reachable;
    std::vector<std::uint8_t> path_entry;
    std::vector<std::uint8_t> obligation_entry;
    std::vector<std::uint64_t> loan_entry;
    std::vector<DropMode> drops;

    void clear() {
        paths.clear();
        root_of.clear();
        holder_of.clear();
        holders.clear();
        loan_of_statement.clear();
        loan_statement.clear();
        reachable.clear();
        path_entry.clear();
        obligation_entry.clear();
        loan_entry.clear();
        drops.clear();
        loan_words = 0;
    }
};

}
