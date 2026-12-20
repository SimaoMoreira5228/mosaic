#pragma once

#include <cstdint>

#include "facts.hpp"
#include "ir/body.hpp"
#include "ir/env.hpp"

namespace mosaic::own {

struct ValidatorCallOrigin {
    bool all_arguments = false;
    bool callee = false;
    std::uint32_t argument = none;

    [[nodiscard]] bool includes_argument(std::uint32_t index) const {
        return all_arguments || index == argument;
    }
};

struct ValidatorReturnOrigin {
    bool constrained = false;
    mir::LocalId designated{};
};

[[nodiscard]] ValidatorCallOrigin
validator_call_origin(const mir::Body& body, const mir::Env& env, const mir::Call& call);

[[nodiscard]] ValidatorReturnOrigin
validator_return_origin(const mir::Body& body, const mir::Env& env);

[[nodiscard]] ViewStorageSummaries validator_view_storage(const mir::Mir& mir, const mir::Env& env);

[[nodiscard]] inline std::uint32_t validator_parameter_loan_count(const mir::Body& body) {
    return body.kind == mir::BodyKind::Function ? body.arg_count : 0;
}

[[nodiscard]] inline std::uint32_t
validator_parameter_loan_id(std::uint32_t real_loans, mir::LocalId parameter) {
    return real_loans + parameter.value - 1;
}

}
