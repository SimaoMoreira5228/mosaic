#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "ir/body.hpp"
#include "span.hpp"

namespace mosaic::mir {

class BodyBuilder {
  public:
    explicit BodyBuilder(Body& body);

    [[nodiscard]] Body& body() {
        return body_;
    }

    [[nodiscard]] bool live() const {
        return current_.valid();
    }

    [[nodiscard]] BlockId current() const {
        return current_;
    }

    LocalId new_local(const LocalDecl& decl);
    LocalId new_temp(sema::TypeRef type);
    BlockId new_block();
    BlockId trap_block(TrapKind kind);
    BlockId unreachable_block();
    bool enter(BlockId block);
    void emit(base::Span span, StatementData data);
    void terminate(base::Span span, TerminatorData data);

    Place place(LocalId local);
    Place place(LocalId local, std::span<const Projection> projections);
    Place project(const Place& base, const Projection& projection);
    Operand constant_operand(const Constant& constant);
    List<Operand> add_operands(std::span<const Operand> operands);
    ObligationId add_obligation(const Obligation& obligation);
    front::ByteRange add_text(std::string_view text);

    void finish();

  private:
    void prune();

    Body& body_;
    BlockId current_;
    std::vector<Statement> open_;
    std::vector<std::uint32_t> predecessors_;
    std::array<BlockId, trap_kind_count> traps_;
    BlockId unreachable_;
};

}
