#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "ir/body.hpp"
#include "ir/env.hpp"
#include "verify/verify.hpp"

namespace mosaic::mir {

class Verifier {
  public:
    Verifier(const Body& body, const Env& env) : body_(body), env_(env) {
    }

    [[nodiscard]] std::vector<VerifyError> run();

  private:
    void check_locals();
    void check_block(BlockId id);
    void check_edges(BlockId id);
    void check_reachability();
    void check_place(const Place& place);
    void check_operand(const Operand& operand);
    void check_statement(const Statement& statement);
    void check_terminator(const Terminator& terminator);
    void check_assign(const Assign& assign);
    void check_call(const Call& call);
    void check_checked(const Checked& checked);
    void check_obligations();
    void walk_block(
        BlockId id,
        std::vector<std::uint32_t>& stack,
        std::vector<BlockId>& work,
        std::vector<std::vector<std::uint32_t>>& entries,
        std::vector<bool>& seen
    );

    [[nodiscard]] sema::TypeRef place_type(const Place& place) const;
    [[nodiscard]] sema::TypeRef operand_type(const Operand& operand) const;
    [[nodiscard]] std::optional<sema::TypeRef> rvalue_type(const Rvalue& value) const;
    [[nodiscard]] bool same(sema::TypeRef lhs, sema::TypeRef rhs) const;
    [[nodiscard]] bool valid_block(BlockId id) const;
    [[nodiscard]] bool valid_local(LocalId id) const;
    [[nodiscard]] sema::TypeKind kind(sema::TypeRef type) const {
        return body_.types.kind(type);
    }

    void fail(std::string message);

    const Body& body_;
    const Env& env_;
    std::vector<VerifyError> errors_;
    BlockId block_;
    std::uint32_t statement_ = 0;
};

}
