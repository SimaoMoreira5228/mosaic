#pragma once

#include <cstddef>
#include <cstdint>

#include "facts.hpp"
#include "ir/body.hpp"
#include "ir/env.hpp"
#include "types/core/type.hpp"

namespace mosaic::own {

struct ResultOrigins {
    bool all_args = false;
    bool callee_value = false;
    std::uint32_t designated = none;

    [[nodiscard]] bool includes_argument(std::uint32_t index) const {
        return all_args || index == designated;
    }
};

struct ReturnOrigin {
    bool constrained = false;
    mir::LocalId designated{};
};

[[nodiscard]] ResultOrigins
call_result_origins(const mir::Body& body, const mir::Env& env, const mir::Call& call);

[[nodiscard]] ReturnOrigin return_origin(const mir::Body& body, const mir::Env& env);

[[nodiscard]] ViewStorageSummaries analysis_view_storage(const mir::Mir& mir, const mir::Env& env);

[[nodiscard]] inline std::uint32_t param_loan_count(const mir::Body& body) {
    return body.kind == mir::BodyKind::Function ? body.arg_count : 0;
}

[[nodiscard]] inline std::uint32_t param_loan_id(std::uint32_t real_loans, mir::LocalId local) {
    return real_loans + local.value - 1;
}

[[nodiscard]] inline bool is_param_loan(std::uint32_t id, std::size_t real_loans) {
    return id >= real_loans;
}

[[nodiscard]] inline mir::LocalId param_loan_local(std::uint32_t id, std::uint32_t real_loans) {
    return mir::LocalId{id - real_loans + 1};
}

}
