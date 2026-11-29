#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "ast/ids.hpp"
#include "interner.hpp"
#include "types/core/type.hpp"

namespace mosaic::sema {

struct Capture {
    std::uint32_t local = 0;
    TypeRef type;
    bool mutated = false;
    base::Symbol name;
};

struct ClosureInfo {
    std::uint32_t unit = 0;
    front::ExprId expr;
    TypeRef sig;
    TypeRef outer_return;
    bool is_move = false;
    bool is_once = false;
    bool early_return = false;
    std::uint32_t first_local = 0;
    std::uint32_t end_local = 0;
    std::uint32_t capture_start = 0;
    std::uint32_t capture_count = 0;

    [[nodiscard]] constexpr bool consumes_captures() const {
        return is_once && is_move;
    }
};

class ClosureTable {
  public:
    [[nodiscard]] std::uint32_t add(const ClosureInfo& info) {
        infos_.push_back(info);
        return static_cast<std::uint32_t>(infos_.size() - 1);
    }

    void set_captures(std::uint32_t id, std::span<const Capture> captures) {
        ClosureInfo& info = infos_[id];
        info.capture_start = static_cast<std::uint32_t>(captures_.size());
        info.capture_count = static_cast<std::uint32_t>(captures.size());
        captures_.insert(captures_.end(), captures.begin(), captures.end());
    }

    [[nodiscard]] const ClosureInfo& info(std::uint32_t id) const {
        return infos_[id];
    }

    [[nodiscard]] ClosureInfo& mutate(std::uint32_t id) {
        return infos_[id];
    }

    [[nodiscard]] std::span<const Capture> captures_of(const ClosureInfo& info) const {
        return std::span<const Capture>(captures_).subspan(info.capture_start, info.capture_count);
    }

    [[nodiscard]] std::span<Capture> mutate_captures(const ClosureInfo& info) {
        return std::span<Capture>(captures_).subspan(info.capture_start, info.capture_count);
    }

    [[nodiscard]] std::size_t size() const {
        return infos_.size();
    }

  private:
    std::vector<ClosureInfo> infos_;
    std::vector<Capture> captures_;
};

}
