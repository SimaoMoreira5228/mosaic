#pragma once

#include <type_traits>
#include <variant>

#include "ir/body.hpp"
#include "ir/terminator.hpp"

namespace mosaic::mir {

template <typename Visit>
void for_each_successor(const Body& body, const Terminator& terminator, Visit&& visit) {
    const auto edge = [&](BlockId target) {
        if (target.valid()) {
            visit(target);
        }
    };

    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, Goto> || std::is_same_v<T, Call>) {
                edge(data.target);
            } else if constexpr (std::is_same_v<T, Branch>) {
                edge(data.then_block);
                edge(data.else_block);
            } else if constexpr (std::is_same_v<T, Switch>) {
                for (const SwitchCase& arm : body.cases[data.cases]) {
                    edge(arm.target);
                }
                edge(data.otherwise);
            } else if constexpr (std::is_same_v<T, Checked>) {
                edge(data.target);
                edge(data.trap);
            }
        },
        terminator.data
    );
}

}
