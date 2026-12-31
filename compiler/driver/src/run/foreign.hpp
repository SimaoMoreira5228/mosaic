#pragma once

#include <memory>
#include <span>
#include <string>
#include <vector>

#include "ir/body.hpp"
#include "run.hpp"

namespace mosaic::driver {

struct Compilation;
struct ForeignRuntime {
    ForeignRuntime() = default;
    ~ForeignRuntime();
    ForeignRuntime(const ForeignRuntime&) = delete;
    ForeignRuntime& operator=(const ForeignRuntime&) = delete;

    [[nodiscard]] std::span<const interp::ForeignCall> calls() const {
        return calls_;
    }

    void* handle = nullptr;
    void (*bind_callback)(void* host, interp::ForeignDispatch dispatch) = nullptr;
    std::string scratch;
    std::vector<interp::ForeignCall> calls_;
};

void configure_foreign_options(ForeignRuntime* runtime, interp::Options& options);

[[nodiscard]] std::unique_ptr<ForeignRuntime>
prepare_foreign_calls(Compilation& compilation, const mir::Mir& mir, std::string& error);

}
